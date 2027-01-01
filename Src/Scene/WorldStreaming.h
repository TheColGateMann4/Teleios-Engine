#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/AssetPreparation.h"
#include "Scene/ComponentTypes.h"
#include "Scene/WorldDescription.h"

#include <functional>
#include <span>
#include <unordered_map>
#include <unordered_set>

class JobSystem;
class Scene;
class SceneCreation;

struct WorldRegionCoordinates
{
	int x = 0;
	int z = 0;

	bool operator==(const WorldRegionCoordinates&) const = default;
};

enum class WorldRegionState
{
	Unloaded, // also where the world has no region
	Preparing, // in jobs, prepared and waiting for its frame, or being created over several frames
	Loaded,
	Failed
};

struct WorldStreamingOptions
{
	float loadRadius = 256.0f; // metres from a point to the square of a region, on x and z
	float unloadRadius = 384.0f; // larger, so that a point at the edge of the load radius doesn't load and unload in turns
	unsigned int preparedAtOnce = 2; // regions
	// of one Update for creating a region, which takes as many calls as it needs. At least one group of entities which
	// belong together is created by each, so 0 means one group, and a large group can take longer
	float createMilliseconds = 1.5f;
};

struct WorldStreamingCounts
{
	size_t regions = 0; // of the world
	size_t loaded = 0;
	size_t preparing = 0;
	size_t failed = 0;
	size_t entities = 0; // which the loaded regions own
};

// keeps the regions of a world loaded which are near some points, such as the cameras or the players of a server.
// Regions are prepared in jobs (AssetPreparation) and then created over a few frames (SceneCreation): complete groups of
// entities appear one after the other, and the region is Loaded once all are there. What the context points to,
// the scene and the jobs have to outlive this. Only for the main thread.
//
// A region owns the entities of its file until they are destroyed or released. Unloading destroys those of them
// which have no parent, with everything below them, also what the game has put there. One which the game has put
// below another entity goes with that one, and the region doesn't own it anymore.
// Settings, ids and the active camera of the scene are never taken from a region.
// Destroying this cancels what is being prepared and leaves the loaded entities in the scene
class WorldStreaming
{
public:
	// after a region was created, with what could not be loaded of it
	using LoadedCallback = std::function<void(WorldRegionCoordinates region, std::span<const Entity> entities, std::span<const std::string> issues)>;
	// before a region is unloaded, while all its entities are valid. Changes can be saved here, and entities released
	using UnloadCallback = std::function<void(WorldRegionCoordinates region, std::span<const Entity> entities)>;

public:
	// throws for a description or options which can't be used
	WorldStreaming(const WorldDescription& description, JobSystem& jobs, Scene& scene, const SceneLoadContext& context,
		const WorldStreamingOptions& options = {});

	// cancels the preparations and removes a region which is half created
	~WorldStreaming();

	WorldStreaming(const WorldStreaming&) = delete;
	WorldStreaming& operator=(const WorldStreaming&) = delete;

public:
	// other radii for the following Updates, with the same rules as those of the options
	void SetRadii(float loadRadius, float unloadRadius);

	// where regions are needed, only x and z count. Without points everything gets unloaded
	void SetPoints(std::span<const DirectX::XMFLOAT3> points);

	// once a frame: starts preparations nearest first, then either goes on with creating a region or unloads one
	void Update();

	// blocks until everything within the load radius is loaded or has failed, for the start of a level or a teleport.
	// What is beyond the unload radius is unloaded first
	void LoadNow();

	// also cancels the preparations. The next Update loads again what is near the points
	void UnloadAll();

	// gives an entity of a region and everything below it to the game, such as a car which left its region.
	// False if no region owns any of them. Throws for a child of an entity of its region, which has to be detached first
	bool Release(Entity entity);

	void SetLoadedCallback(LoadedCallback callback);
	void SetUnloadCallback(UnloadCallback callback);

public: // queries
	// of the square which has the position, whether the world has a region there or not
	WorldRegionCoordinates GetCoordinates(const DirectX::XMFLOAT3& position) const;

	bool HasRegion(WorldRegionCoordinates region) const;
	WorldRegionState GetState(WorldRegionCoordinates region) const;

	// those which still exist, oldest first. Empty unless loaded
	std::vector<Entity> GetEntities(WorldRegionCoordinates region) const;

	// why the region failed, empty otherwise
	const std::string& GetError(WorldRegionCoordinates region) const;

	WorldStreamingCounts GetCounts() const;

	// between 0 and 1 of the regions within the load radius, for a loading screen. Failed ones count as done
	float GetProgress() const;

private:
	struct Region
	{
		WorldRegionCoordinates coordinates;
		AssetId scene;
		WorldRegionState state = WorldRegionState::Unloaded;
		AssetPreparation preparation;
		std::vector<Entity> entities;
		std::string error;
		std::unique_ptr<SceneCreation> creation; // while it is being created, the state stays Preparing
		std::unordered_set<std::string> materials; // which the creation has added
	};

	struct NearRegion
	{
		double distance = 0.0;
		size_t index = 0;
	};

private: // helpers
	const Region* FindRegion(WorldRegionCoordinates region) const;

	// from the nearest point to the square of the region, infinite without points
	double GetDistance(const Region& region) const;

	// regions within the radius of a point, nearest first
	std::vector<NearRegion> FindNear(double radius) const;

	void SetState(size_t index, WorldRegionState state);
	void StartPreparation(size_t index, JobPriority priority);

	// preparations and failures which are out of the unload radius
	void DropUnwanted();

	// SIZE_MAX if there is none
	size_t FindRegionToUnload() const;
	size_t FindRegionToCreate() const;

	// goes on with creating the region, for at least one group of entities
	void Create(size_t index, double milliseconds);
	void Unload(size_t index);

	// after a creation has ended, in whichever way
	void EndCreation(Region& region);
	void ReleaseMaterials();

private:
	JobSystem& m_jobs;
	Scene& m_scene;
	SceneLoadContext m_context;
	WorldStreamingOptions m_options;
	double m_regionSize = 0.0;
	DirectX::XMFLOAT2 m_origin = {};

	std::vector<Region> m_regions;
	std::unordered_map<std::uint64_t, size_t> m_byCoordinates;
	std::vector<size_t> m_active; // those which are not unloaded
	std::vector<DirectX::XMFLOAT3> m_points;

	std::unordered_set<std::string> m_materials; // which regions have added to the scene
	size_t m_creating = SIZE_MAX; // the one region which is being created

	LoadedCallback m_onLoaded;
	UnloadCallback m_onUnload;

	bool m_wasCreatedLast = false; // creating and unloading take turns if both wait
	bool m_isBusy = false; // while regions are created or unloaded
};
