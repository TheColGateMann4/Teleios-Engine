#include "SceneActionTypes.h"

#include "Macros/ErrorMacros.h"
#include "Scene/ComponentTypes.h"
#include "Scene/SceneActions.h"

#include <cmath>
#include <format>

// found by the descriptions which use these types
void Describe(EnumBuilder<SceneActionKind>& type)
{
	type.SetName("SceneActionKind");
	type.Value("Timeout", SceneActionKind::Timeout);
	type.Value("Interval", SceneActionKind::Interval);
	type.Value("Coroutine", SceneActionKind::Coroutine);
}

void Describe(TypeBuilder<SavedSceneAction>& type)
{
	type.SetName("SceneAction");
	type.Field("action", &SavedSceneAction::action);
	type.Field("kind", &SavedSceneAction::kind);
	type.Field("time", &SavedSceneAction::time);
	type.Field("interval", &SavedSceneAction::interval);
	type.Field("isRealtime", &SavedSceneAction::isRealtime);
	type.Field("step", &SavedSceneAction::step);
	type.Field("hasWait", &SavedSceneAction::hasWait);
}

namespace
{
	struct SavedSceneActions
	{
		std::vector<SavedSceneAction> actions;
	};

	void Describe(TypeBuilder<SavedSceneActions>& type)
	{
		type.SetName("SceneActions");
		type.Field("actions", &SavedSceneActions::actions);
	}

	// those which are not over
	SavedSceneActions Collect(const Scene& scene, Entity entity)
	{
		SavedSceneActions result;

		for (const SceneActionsComponent::Entry& entry : scene.GetRegistry().Get<SceneActionsComponent>(entity).entries)
			if (std::optional<SavedSceneAction> saved = SceneActions::GetSaved(scene, entry))
				result.actions.push_back(std::move(*saved));

		return result;
	}

	void Load(ComponentLoadContext& context, Entity entity, const SavedSceneAction& saved)
	{
		if (saved.action.empty() || !std::isfinite(saved.time) || saved.time < 0.0f || !std::isfinite(saved.interval)
			|| (saved.kind == SceneActionKind::Interval && saved.interval < SceneActions::minInterval))
		{
			context.Report(entity, "SceneActions", std::format("an action {} has values which can't be used", saved.action));
			return;
		}

		if (!SceneActions::IsRegistered(saved))
			context.issues.push_back(std::format("Entity {}: {} action {} is not registered, it is kept and does nothing",
				context.scene.GetDisplayName(entity), saved.kind == SceneActionKind::Coroutine ? "coroutine" : "timer", saved.action));
		else if (context.Try(entity, "SceneActions " + saved.action, [&]() { SceneActions::Resume(context.scene, entity, saved); }))
			return;

		context.Try(entity, "SceneActions " + saved.action, [&]() { SceneActions::Keep(context.scene, entity, saved); });
	}
}

ComponentType SceneActionTypes::Create()
{
	ComponentType type;
	type.name = GetType<SavedSceneActions>().GetName();

	type.has = [](const Registry& registry, Entity entity) { return registry.Has<SceneActionsComponent>(entity); };

	// nothing is written while nothing is active
	type.canWrite = [](ComponentSaveContext& context, Entity entity) { return !Collect(context.scene, entity).actions.empty(); };

	type.write = [](ComponentSaveContext& context, Entity entity) { context.writer.Write(Collect(context.scene, entity)); };

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedSceneActions saved;

			THROW_INTERNAL_ERROR_IF("Scene actions are damaged", !context.reader.Read(saved));

			if (saved.actions.size() > SceneActions::maxPerEntity)
			{
				context.Report(entity, "SceneActions", "there are too many");
				return;
			}

			// an action may need the other components
			context.afterComponents.push_back([&context, entity, actions = std::move(saved.actions)]()
				{
					for (const SavedSceneAction& action : actions)
						if (context.scene.IsAlive(entity))
							Load(context, entity, action);
				});
		};

	return type;
}
