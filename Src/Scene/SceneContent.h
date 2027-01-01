#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/SceneFile.h"

#include <functional>
#include <memory>
#include <span>

class AssetLibrary;
struct TerrainTileData;
struct PrefabPlacement;
struct PreparationNeeds;

// the content of scene and prefab files, read once and then added to scenes any number of times. What is costly to make,
// such as models, physics shapes and the objects of the tables, is made once and shared by all of them.
// Implemented in SceneFile.cpp, next to the writing of the format
class SceneContent
{
public:
	// reads and checks what needs no scene, throws for damaged data. The data has to outlive this
	explicit SceneContent(std::span<const std::byte> data);
	~SceneContent();

	SceneContent(const SceneContent&) = delete;
	SceneContent& operator=(const SceneContent&) = delete;

public:
	// false for the content of a prefab
	bool HasSettings() const;

	// of the entities without parent
	size_t GetRootCount() const;

	// adds the entities to the scene. With a placement everything gets new ids and neither settings nor camera change,
	// and its only root is put there before anything is made at the place of an entity.
	// Throws for damaged data, what was created until then is in the result
	void Create(Scene& scene, const SceneLoadContext& context, const PrefabPlacement* placement, SceneLoadResult& result);

	// what the exception which is being handled says
	static std::string GetExceptionReason();

public: // for preparing in the background, see AssetPreparation
	struct PreparedTables
	{
		std::string problem; // why something of the tables can't be used, empty if all can
		std::vector<MaterialData> materials; // of the content, with their render textures
		std::vector<std::shared_ptr<const TerrainTileData>> terrains; // all tiles of the content
		std::vector<std::shared_ptr<const TerrainTileData>> colliderTerrains; // those whose height field a body has
	};

	// reads only, so it may run on a worker while nothing else uses this
	void CollectNeeds(PreparationNeeds& needs) const;

	// why a load with the context would throw, empty if it has what is needed
	std::string FindMissingSystem(const SceneLoadContext& context) const;

	// functions which make the physics shapes whose bodies need cooked data, with their indices. Each has what it needs
	// itself, so that it can run on a worker
	std::vector<std::pair<size_t, std::function<std::shared_ptr<const PhysicsShape>()>>> GetShapeJobs() const;

	void SetPreparedShape(size_t index, std::shared_ptr<const PhysicsShape> shape);

	// creates the objects of the tables, which a later load with the same context uses. Throws for damaged data
	PreparedTables PrepareTables(const SceneLoadContext& context);

private:
	struct Data;

private:
	std::unique_ptr<Data> m_data;
};

// the content of an imported scene which was read ahead of its load. Shared while someone holds it, the load takes it
struct SceneContentAsset
{
	// reads and checks the file, may run on a worker. Throws like a load of the asset
	SceneContentAsset(const AssetLibrary& library_, AssetId id_);

	SceneContentAsset(const SceneContentAsset&) = delete;
	SceneContentAsset& operator=(const SceneContentAsset&) = delete;

	// main thread only. Returns the one which is shared already if there is one
	static std::shared_ptr<SceneContentAsset> Share(std::shared_ptr<SceneContentAsset> asset);

	// main thread only, nullptr without one. It isn't found again, so that two loads don't share their objects
	static std::shared_ptr<SceneContentAsset> Take(const AssetLibrary& library, AssetId id);

	const AssetLibrary* const library;
	const AssetId id;
	const std::vector<std::byte> data;
	SceneContent content; // reads data
};
