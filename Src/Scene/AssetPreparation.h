#pragma once
#include "Includes/CppIncludes.h"
#include "Assets/AssetId.h"
#include "Scene/ComponentTypes.h"
#include "Scene/ModelShapes.h"
#include "System/JobSystem.h"

#include <memory>
#include <span>

class SceneContent;

// prepares in jobs what loading a model, prefab or scene takes long for, so that the usual load afterwards costs little
// and gives the same entities and issues. What needs Graphics is done by small functions in JobSystem::UpdateMainThread.
// The handle owns what was prepared: keep it until the load is done. Dropping the last copy cancels what has not run
// and frees the rest. Only for the main thread.
//
// What the context points to has to outlive the handle, the asset library also the jobs of the system.
// Without Graphics only what needs no GPU is prepared, such as on a server
class AssetPreparation
{
public:
	AssetPreparation() = default;

public:
	// for AddModelFromFile with this path and scale. With shape types their shapes of ModelShapes are made, for the root entity
	static AssetPreparation PrepareModel(JobSystem& jobs, const SceneLoadContext& context, std::string path, float scale = 1.0f,
		std::span<const ModelShapeType> shapes = {}, JobPriority priority = JobPriority::Background);

	// for Prefab::GetShared and Instantiate with the same context
	static AssetPreparation PreparePrefab(JobSystem& jobs, const SceneLoadContext& context, std::string_view path, JobPriority priority = JobPriority::Background);
	static AssetPreparation PreparePrefab(JobSystem& jobs, const SceneLoadContext& context, AssetId id, JobPriority priority = JobPriority::Background);

	// for SceneFile::LoadAsset with the same context
	static AssetPreparation PrepareScene(JobSystem& jobs, const SceneLoadContext& context, std::string_view path, JobPriority priority = JobPriority::Background);
	static AssetPreparation PrepareScene(JobSystem& jobs, const SceneLoadContext& context, AssetId id, JobPriority priority = JobPriority::Background);

public:
	// false for an empty handle, which is never done
	bool IsValid() const;

	// everything was prepared or has failed, also if the job system was destroyed before that
	bool IsDone() const;

	// something could not be prepared, also known before it is done. Loading gives the exception or issue for it
	bool HasFailed() const;

	// of the first failure, empty without one
	const std::string& GetError() const;

	// between 0 and 1, never goes back
	float GetProgress() const;

	// finishes on the calling thread, which takes part in the jobs. Never throws for what can't be prepared
	void Wait();

public: // used by SceneFile and Prefab, which have read the content. It has to outlive the handle
	static AssetPreparation PrepareContent(JobSystem& jobs, const SceneLoadContext& context, SceneContent& content,
		JobPriority priority = JobPriority::Normal);

private:
	struct State;

private:
	explicit AssetPreparation(std::shared_ptr<State> state);

private:
	std::shared_ptr<State> m_state;
};
