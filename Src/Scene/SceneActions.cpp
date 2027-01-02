#include "SceneActions.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <format>
#include <map>

namespace
{
	using SceneActions::CoroutineAction;
	using SceneActions::TimerAction;
	using Entry = SceneActionsComponent::Entry;

	// one of both. Shared, so that what runs keeps its function after Unregister
	struct Action
	{
		std::shared_ptr<const TimerAction> timer;
		std::shared_ptr<const CoroutineAction> coroutine;
	};

	std::map<std::string, Action, std::less<>>& GetActions()
	{
		static std::map<std::string, Action, std::less<>> actions = []()
			{
				std::map<std::string, Action, std::less<>> result;
				result[std::string(SceneActions::destroyEntity)].timer =
					std::make_shared<const TimerAction>([](Scene& scene, Entity owner) { scene.DestroyEntity(owner); });

				return result;
			}();

		return actions;
	}

	void Register(std::string name, Action action)
	{
		THROW_INTERNAL_ERROR_IF("A scene action needs a name", name.empty());
		THROW_INTERNAL_ERROR_IF(("Scene action is registered twice: " + name).c_str(), GetActions().contains(name));

		GetActions().emplace(std::move(name), std::move(action));
	}

	Action Require(std::string_view name, bool isCoroutine)
	{
		const auto found = GetActions().find(name);

		THROW_INTERNAL_ERROR_IF(std::format("There is no {} action {}", isCoroutine ? "coroutine" : "timer", name).c_str(),
			found == GetActions().end() || (isCoroutine ? !found->second.coroutine : !found->second.timer));

		return found->second;
	}

	bool IsOver(const Scene& scene, const Entry& entry)
	{
		if (!entry.timer.IsNull())
			return !scene.IsTimerActive(entry.timer);

		return !entry.coroutine.IsNull() && !scene.IsCoroutineRunning(entry.coroutine);
	}

	// before something is started: removes what is over now and then, so that many short timers don't pile up
	void Prepare(Scene& scene, Entity owner)
	{
		THROW_INTERNAL_ERROR_IF("A scene action needs a living owner", !scene.IsAlive(owner));

		SceneActionsComponent* component = scene.GetRegistry().TryGet<SceneActionsComponent>(owner);

		if (component == nullptr || component->entries.size() < (std::min)(component->cleanSize, SceneActions::maxPerEntity))
			return;

		std::erase_if(component->entries, [&](const Entry& entry) { return IsOver(scene, entry); });
		component->cleanSize = (std::max)(size_t{ 8 }, 2 * component->entries.size());

		THROW_OBJECT_STATE_ERROR_IF("The entity has too many scene actions", component->entries.size() >= SceneActions::maxPerEntity);
	}

	void Add(Scene& scene, Entity owner, Entry entry)
	{
		// the first part of a coroutine can have destroyed its owner or ended already. A timer which was just set
		// can't be over, so that DestroyAfter doesn't look for it among all timers
		if (!scene.IsAlive(owner) || (!entry.coroutine.IsNull() && IsOver(scene, entry)))
			return;

		Registry& registry = scene.GetRegistry();
		SceneActionsComponent* component = registry.TryGet<SceneActionsComponent>(owner);

		if (component == nullptr)
			component = &registry.Add<SceneActionsComponent>(owner);

		auto position = component->entries.end();

		// a coroutine can have started others before it returned, which the scheduler has behind it
		if (!entry.IsKept())
			position = std::ranges::find_if(component->entries, [&](const Entry& other)
				{
					return entry.timer.IsNull() ? other.coroutine.id > entry.coroutine.id : other.timer.id > entry.timer.id;
				});

		component->entries.insert(position, std::move(entry));
	}

	std::move_only_function<void()> MakeCallback(Scene& scene, Entity owner, std::shared_ptr<const TimerAction> action)
	{
		return [&scene, owner, action = std::move(action)]() { (*action)(scene, owner); };
	}

	// what has to live as long as the coroutine, which is destroyed first
	struct Running
	{
		Running(std::shared_ptr<const CoroutineAction> action_, std::shared_ptr<CoroutineProgress> progress_, Coroutine coroutine_)
			:
			action(std::move(action_)),
			progress(std::move(progress_)),
			coroutine(std::move(coroutine_))
		{}

		Running(const Running&) = delete;
		Running(Running&&) = delete;
		Running& operator=(const Running&) = delete;
		Running& operator=(Running&&) = delete;

		std::shared_ptr<const CoroutineAction> action;
		std::shared_ptr<CoroutineProgress> progress;
		Coroutine coroutine;
	};

	// a parameter which can be copied, otherwise the compiler warns about the frame without a line, which MSBuild can't read
	Coroutine Run(std::shared_ptr<Running> running)
	{
		co_await std::move(running->coroutine);
	}

	std::shared_ptr<Running> MakeRunning(Scene& scene, Entity owner, std::shared_ptr<const CoroutineAction> action,
		std::shared_ptr<CoroutineProgress> progress)
	{
		Coroutine coroutine = (*action)(&scene, owner, progress.get());

		THROW_INTERNAL_ERROR_IF("A scene action made no coroutine", !coroutine.IsValid());

		return std::make_shared<Running>(std::move(action), std::move(progress), std::move(coroutine));
	}
}

float CoroutineProgress::TakeWait(float seconds)
{
	const float wait = GetSavedWait().value_or(seconds);
	savedWait.reset();

	return wait;
}

std::optional<float> CoroutineProgress::GetSavedWait() const
{
	return step == savedStep ? savedWait : std::nullopt;
}

void SceneActions::RegisterTimer(std::string name, TimerAction action)
{
	THROW_INTERNAL_ERROR_IF("A scene action needs a function", !action);

	Register(std::move(name), { std::make_shared<const TimerAction>(std::move(action)), nullptr });
}

void SceneActions::RegisterCoroutine(std::string name, CoroutineAction action)
{
	THROW_INTERNAL_ERROR_IF("A scene action needs a function", !action);

	Register(std::move(name), { nullptr, std::make_shared<const CoroutineAction>(std::move(action)) });
}

void SceneActions::Unregister(std::string_view name)
{
	THROW_INTERNAL_ERROR_IF("Actions of the engine can't be removed", name == destroyEntity);

	if (const auto found = GetActions().find(name); found != GetActions().end())
		GetActions().erase(found);
}

TimerHandle SceneActions::StartTimeout(Scene& scene, Entity owner, float delay, std::string_view action, bool isRealtime)
{
	const Action function = Require(action, false);
	Prepare(scene, owner);

	Entry entry;
	entry.saved = { std::string(action), SceneActionKind::Timeout, 0.0f, 0.0f, isRealtime };
	entry.timer = scene.SetTimeout(owner, delay, MakeCallback(scene, owner, function.timer), isRealtime);

	const TimerHandle handle = entry.timer;
	Add(scene, owner, std::move(entry));

	return handle;
}

TimerHandle SceneActions::StartInterval(Scene& scene, Entity owner, float interval, std::string_view action, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("The interval of a scene action is too short", !(interval >= minInterval));

	const Action function = Require(action, false);
	Prepare(scene, owner);

	Entry entry;
	entry.saved = { std::string(action), SceneActionKind::Interval, 0.0f, interval, isRealtime };
	entry.timer = scene.SetInterval(owner, interval, MakeCallback(scene, owner, function.timer), isRealtime);

	const TimerHandle handle = entry.timer;
	Add(scene, owner, std::move(entry));

	return handle;
}

CoroutineHandle SceneActions::StartCoroutine(Scene& scene, Entity owner, std::string_view action)
{
	const Action function = Require(action, true);
	Prepare(scene, owner);

	Entry entry;
	entry.saved = { std::string(action), SceneActionKind::Coroutine };
	entry.progress = std::make_shared<CoroutineProgress>();

	// runs up to its first wait
	entry.coroutine = scene.StartCoroutine(owner, Run(MakeRunning(scene, owner, function.coroutine, entry.progress)));

	const CoroutineHandle handle = entry.coroutine;
	Add(scene, owner, std::move(entry));

	return handle;
}

bool SceneActions::IsRegistered(const SavedSceneAction& saved)
{
	const auto found = GetActions().find(saved.action);

	if (found == GetActions().end())
		return false;

	return saved.kind == SceneActionKind::Coroutine ? found->second.coroutine != nullptr : found->second.timer != nullptr;
}

std::optional<SavedSceneAction> SceneActions::GetSaved(const Scene& scene, const SceneActionsComponent::Entry& entry)
{
	SavedSceneAction saved = entry.saved;

	if (entry.IsKept())
		return saved;

	if (IsOver(scene, entry))
		return std::nullopt;

	if (!entry.timer.IsNull())
		// below zero while an interval catches up
		saved.time = (std::max)(0.0f, scene.GetTimerScheduler().GetRemaining(entry.timer).value_or(0.0f));
	else
	{
		// one which didn't get to it yet still has the rest of the load
		std::optional<float> wait = entry.progress->GetSavedWait();

		if (!wait)
			wait = scene.GetCoroutineScheduler().GetRemainingWait(entry.coroutine);

		saved.step = entry.progress->step;
		saved.hasWait = wait.has_value();
		saved.time = (std::max)(0.0f, wait.value_or(0.0f));
	}

	return saved;
}

void SceneActions::Resume(Scene& scene, Entity owner, const SavedSceneAction& saved)
{
	const bool isCoroutine = saved.kind == SceneActionKind::Coroutine;
	const Action function = Require(saved.action, isCoroutine);
	Prepare(scene, owner);

	Entry entry;
	entry.saved = saved;

	if (isCoroutine)
	{
		entry.progress = std::make_shared<CoroutineProgress>();
		entry.progress->step = saved.step;
		entry.progress->savedStep = saved.step;

		if (saved.hasWait)
			entry.progress->savedWait = saved.time;

		// not during the load: the scene may not be simulated, and what it needs may not be there yet
		std::shared_ptr<Running> running = MakeRunning(scene, owner, function.coroutine, entry.progress);

		// the action can have destroyed it
		if (!scene.IsAlive(owner))
			return;

		entry.coroutine = scene.GetCoroutineScheduler().StartAtNextUpdate(owner, Run(std::move(running)));
	}
	else if (saved.kind == SceneActionKind::Interval)
		entry.timer = scene.GetTimerScheduler().ResumeInterval(owner, saved.time, saved.interval,
			MakeCallback(scene, owner, function.timer), saved.isRealtime);
	else
		entry.timer = scene.SetTimeout(owner, saved.time, MakeCallback(scene, owner, function.timer), saved.isRealtime);

	Add(scene, owner, std::move(entry));
}

void SceneActions::Keep(Scene& scene, Entity owner, SavedSceneAction saved)
{
	Prepare(scene, owner);

	Entry entry;
	entry.saved = std::move(saved);

	Add(scene, owner, std::move(entry));
}

void SceneActions::ReportUnsaved(const Scene& scene, std::span<const std::pair<std::uint64_t, Entity>> entities, bool withOwnerless,
	std::vector<std::string>& issues)
{
	// counted once for all, a scene can have thousands of timers
	std::unordered_map<Entity, size_t> timers = scene.GetTimerScheduler().GetActiveCounts();
	std::unordered_map<Entity, size_t> coroutines = scene.GetCoroutineScheduler().GetActiveCounts();

	if (timers.empty() && coroutines.empty())
		return;

	const auto report = [&](Entity owner)
		{
			size_t& timerCount = timers[owner];
			size_t& coroutineCount = coroutines[owner];

			if (timerCount == 0 && coroutineCount == 0)
				return;

			if (const SceneActionsComponent* component = scene.GetRegistry().TryGet<SceneActionsComponent>(owner))
				for (const Entry& entry : component->entries)
				{
					if (!entry.IsKept() && !IsOver(scene, entry))
						(entry.timer.IsNull() ? coroutineCount : timerCount)--;
				}

			const std::string subject = owner.IsNull() ? std::string("The scene") : std::format("Entity {}", scene.GetDisplayName(owner));
			const char* reason = owner.IsNull() ? "without an owner can't be saved" : "can't be saved, they have no registered action";

			if (timerCount != 0)
				issues.push_back(std::format("{}: {} timers {}", subject, timerCount, reason));

			if (coroutineCount != 0)
				issues.push_back(std::format("{}: {} coroutines {}", subject, coroutineCount, reason));
		};

	for (const auto& [id, entity] : entities)
		report(entity);

	if (withOwnerless)
		report(Entity());
}
