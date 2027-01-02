#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Components/SceneActionsComponent.h"
#include "Scene/Coroutine.h"
#include "Scene/CoroutineScheduler.h"
#include "Scene/TimerScheduler.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class Scene;

// how far a coroutine of SceneActions got, which is what scene files keep of it besides the rest of its wait.
// A load starts the coroutine again, so it writes 'step' when it gets further, skips what is before its step and
// waits with TakeWait, so that a wait goes on instead of starting over:
//
//	if (pProgress->step == 0)
//	{
//		co_await WaitForSeconds{ pProgress->TakeWait(5.0f) };
//		Open(*pScene, owner);
//		pProgress->step = 1;
//	}
//
// What runs before its first wait runs again after each load
struct CoroutineProgress
{
	int step = 0;

	// set by a load: the rest of the wait which was saved, and the step at which it was saved
	std::optional<float> savedWait;
	int savedStep = 0;

	// the saved rest the first time after a load, unless the step changed since, otherwise 'seconds'
	float TakeWait(float seconds);

	// the saved rest which TakeWait would still give
	std::optional<float> GetSavedWait() const;
};

// timers and coroutines of entities which scene files, prefabs and fragments keep: they run a function which is
// registered by name, since a function or coroutine frame can't be written. Registered by a game at startup.
// Timers and coroutines which are started on Scene directly are not saved, which the issues of a save tell.
// Main thread only
namespace SceneActions
{
	// built in, used by Scene::DestroyAfter
	inline constexpr std::string_view destroyEntity = "DestroyEntity";

	// shorter intervals would stall the update, and longer lists only come from damaged files
	inline constexpr float minInterval = 1e-6f;
	inline constexpr size_t maxPerEntity = 65536;

	using TimerAction = std::function<void(Scene&, Entity owner)>;

	// is called to make the coroutine. A lambda may be a coroutine itself, it lives as long as its coroutines.
	// Pointers, since MSVC warns about coroutines with reference parameters in a way which MSBuild fails on
	using CoroutineAction = std::function<Coroutine(Scene*, Entity owner, CoroutineProgress*)>;

	// timers and coroutines share the names. Throw for an empty name and one which is taken
	void RegisterTimer(std::string name, TimerAction action);
	void RegisterCoroutine(std::string name, CoroutineAction action);

	// what runs goes on. Nothing happens for an unknown name, the built in action can't be removed
	void Unregister(std::string_view name);

	// like those of Scene, which also cancels and queries them. Throw without a living owner and for an unknown action
	TimerHandle StartTimeout(Scene& scene, Entity owner, float delay, std::string_view action, bool isRealtime = false);
	TimerHandle StartInterval(Scene& scene, Entity owner, float interval, std::string_view action, bool isRealtime = false);
	CoroutineHandle StartCoroutine(Scene& scene, Entity owner, std::string_view action);

	// for scene files

	bool IsRegistered(const SavedSceneAction& saved);

	// what a file holds of the entry, nothing for one which is over
	std::optional<SavedSceneAction> GetSaved(const Scene& scene, const SceneActionsComponent::Entry& entry);

	// starts a registered one with what was left of it. A coroutine only runs from the next update on.
	// Throws if the action can't make it
	void Resume(Scene& scene, Entity owner, const SavedSceneAction& saved);

	// one which can't run: it does nothing and is saved as it is
	void Keep(Scene& scene, Entity owner, SavedSceneAction saved);

	// issues for the timers and coroutines of the saved entities which are not saved, and for those without an owner
	void ReportUnsaved(const Scene& scene, std::span<const std::pair<std::uint64_t, Entity>> entities, bool withOwnerless,
		std::vector<std::string>& issues);
}
