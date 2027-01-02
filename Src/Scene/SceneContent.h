#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/SceneFile.h"
#include "Scene/ComponentTypes.h"
#include "Scene/SceneTables.h"

#include <functional>
#include <memory>
#include <span>
#include <unordered_set>

class AssetLibrary;
struct TerrainTileData;
struct PrefabPlacement;
struct PreparationNeeds;

// what SceneFile writes for a SceneFragment, besides the content: the shared objects themselves, so that entities which
// come back share them again with those which stayed, and nothing is made twice
struct FragmentContent
{
	std::span<const Entity> entities; // which are written, in any order
	SceneTableContents tables; // by the indices of the content
	std::vector<std::shared_ptr<const PhysicsShape>> shapes; // by the indices of the content, null for height fields
};

// where the entities of a fragment go. Its content has no settings, and the ids which they had in the scene
struct FragmentPlacement
{
	struct Root
	{
		std::uint64_t id = 0;
		std::uint64_t parent = ObjectWriter::nullEntityId; // which is not part of the fragment
		size_t place = 0; // among the children of the parent
	};

	bool keepsIds = false; // false: a copy
	std::span<const Root> roots; // sorted by parent and place
	const std::unordered_map<std::uint64_t, Entity>* living = nullptr; // ids of the entities which the scene has before
};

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
	void Create(Scene& scene, const SceneLoadContext& context, const PrefabPlacement* placement, SceneLoadResult& result,
		const FragmentPlacement* fragment = nullptr);

	// of the fragment which was written with the content: used instead of reading the tables and making the shapes
	void SetObjects(SceneTableContents tables, std::vector<std::shared_ptr<const PhysicsShape>> shapes);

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
	friend class SceneCreation;

	struct Data;
	class Builder; // creates the entities

private:
	std::unique_ptr<Data> m_data;
};

// the content of an imported scene which was read ahead of its load. Shared while someone holds it, the load takes it
struct SceneContentAsset
{
	// reads and checks the file, may run on a worker. Throws like a load of the asset
	SceneContentAsset(const AssetLibrary& library_, AssetId id_);

	// of a content which is no imported asset, such as one read from a source file. Never shared, library is null
	explicit SceneContentAsset(std::vector<std::byte> data_);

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

// the creation of an imported scene in steps, such as a region of a world: its entities are added to the scene, never as a
// scene of its own. Groups of entities which belong together, which is a hierarchy and what its components refer to, appear
// complete one after the other, so that no one sees half of them. Nothing else of the content is visible until then.
// The scene has to outlive this. Only for the main thread
class SceneCreation
{
public:
	// takes the content which was prepared, or reads it. Creates nothing yet, throws like a load of the asset
	static std::unique_ptr<SceneCreation> FromAsset(Scene& scene, AssetId id, const SceneLoadContext& context);
	// of a content which the caller made, such as for an editor which shows a scene file which isn't imported
	static std::unique_ptr<SceneCreation> FromContent(Scene& scene, std::shared_ptr<SceneContentAsset> content, const SceneLoadContext& context);

	// removes what was created, unless it is complete
	~SceneCreation();

	SceneCreation(const SceneCreation&) = delete;
	SceneCreation& operator=(const SceneCreation&) = delete;

public:
	// creates groups until the time is used, at least one. True once everything is there. With a finite time the meshes
	// may also take several updates of the scene to be drawn. Throws like a load, after which this has to be destroyed
	bool Step(double milliseconds);

	// between 0 and 1
	float GetProgress() const;

	// gives entities to the caller: they stay if this is destroyed, and the result doesn't list them
	void Release(const std::unordered_set<Entity>& entities);

	// entities, roots and issues are complete once Step returned true. Before that the entities have handles of all, also
	// of those which are not there yet
	const SceneLoadResult& GetResult() const;

private:
	SceneCreation(std::shared_ptr<SceneContentAsset> asset, Scene& scene, const SceneLoadContext& context);

private:
	std::shared_ptr<SceneContentAsset> m_asset;
	SceneLoadContext m_context;
	Scene* m_pScene = nullptr;
	SceneLoadResult m_result;
	std::unique_ptr<SceneContent::Builder> m_builder; // refers to the members above
};
