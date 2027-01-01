#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Assets/AssetPath.h"
#include "Ecs/Entity.h"
#include "Scene/ComponentTypes.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>

struct AnimationSet;
class Prefab;
class Scene;
class SceneContent;

// where an instance goes. What isn't given is taken from the saved transform of the root, its scale always
struct PrefabPlacement
{
	// of the root, relative to the parent like every transform
	std::optional<DirectX::XMFLOAT3> position;
	std::optional<DirectX::XMFLOAT4> rotation; // quaternion
	Entity parent; // null: a root of the scene. Below a parent the root gets no physics body, which the issues tell
};

struct PrefabInstance
{
	Entity root;
	std::vector<Entity> entities; // all of the instance, in the order of the prefab
	std::vector<std::string> issues; // what was left out or changed
};

struct PrefabCreateResult
{
	std::shared_ptr<Prefab> prefab;
	std::vector<std::string> issues; // what was left out
};

// an entity with everything below it, which can be added to scenes any number of times. Its content has the format of
// scene files without settings, with only the materials, shapes and table entries which its entities use.
// It keeps what it made for its instances, so that further ones read no file and make no shapes, clips or geometry again.
// Instances are copies with new ids. They share what can't be changed, and render textures. Main thread only.
// Replication::RegisterPrefab is something else: there a function of the game makes the entities
class Prefab
{
public:
	~Prefab();

	Prefab(const Prefab&) = delete;
	Prefab& operator=(const Prefab&) = delete;

public:
	// throws for data which is damaged or no content of a prefab
	static std::shared_ptr<Prefab> FromData(std::vector<std::byte> data);

	// of the entity and its children. References to other entities become null, which the issues tell
	static PrefabCreateResult CreateFromEntity(const Scene& scene, Entity root, const AssetLibrary* library = nullptr);

public: // imported prefabs, from the given library or the shared one. Shared while someone holds them
	static std::shared_ptr<Prefab> GetShared(std::string_view path, const AssetLibrary* library = nullptr); // path of the source
	static std::shared_ptr<Prefab> GetShared(AssetId id, const AssetLibrary* library = nullptr);

public: // files of AssetType::Prefab
	static std::shared_ptr<Prefab> LoadFromFile(const std::filesystem::path& path, const AssetLibrary* library = nullptr);
	void SaveToFile(const std::filesystem::path& path, const AssetLibrary* library = nullptr);

public:
	const std::vector<std::byte>& GetData() const;

	// empty unless the prefab is a file which the library knows. Instances get a PrefabComponent with it
	const AssetPath& GetAsset() const;

	// works where a load of a scene file does, with the same context. Throws for damaged data and for what the context
	// lacks, the scene then has none of the entities after its next update
	PrefabInstance Instantiate(Scene& scene, const SceneLoadContext& context = {}, const PrefabPlacement& placement = {});

private:
	friend class AssetPreparation;

	explicit Prefab(std::vector<std::byte> data);

	// reads an imported prefab without sharing it, may run on a worker
	static std::shared_ptr<Prefab> Read(AssetId id, const AssetLibrary& library);

	// makes it the shared one of its asset, unless there is one, which is returned then
	static std::shared_ptr<Prefab> Share(std::shared_ptr<Prefab> prefab, const AssetLibrary& library);

	SceneContent& GetContent();

	// takes the asset of the path, if the library knows it
	void SetAssetPath(const std::filesystem::path& path, const AssetLibrary* library);

	// what would be dropped while no instance uses it
	void Hold(Scene& scene, std::span<const Entity> entities, const Graphics* graphics);

private:
	const std::vector<std::byte> m_data;
	std::unique_ptr<SceneContent> m_content; // reads m_data
	AssetPath m_asset;

	std::vector<std::shared_ptr<const AnimationSet>> m_animations;
	std::vector<std::shared_ptr<const void>> m_geometry;
	std::vector<const Graphics*> m_heldFor; // with which Hold ran
};
