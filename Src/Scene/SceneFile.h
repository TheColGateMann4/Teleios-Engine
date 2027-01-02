#pragma once
#include "Includes/CppIncludes.h"
#include "Assets/AssetId.h"
#include "Ecs/Entity.h"
#include "Scene/ComponentTypes.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <unordered_set>

class AssetLibrary;
class Prefab;
class Scene;
class SceneContent;
struct FragmentContent;

struct SceneSaveResult
{
	std::vector<std::byte> data;
	std::vector<std::string> issues; // what was left out
};

struct SceneLoadResult
{
	std::vector<Entity> roots; // of the loaded entities, oldest first
	std::vector<Entity> entities; // all loaded ones, oldest first
	std::vector<std::string> issues; // what was left out or changed
};

// saves and loads whole scenes, also without a GPU. Prefab files have the same content, see Prefab.h.
// What can be saved is told by ComponentTypes. Meshes and materials are only made if the context has Graphics, in Scene initialization or while the application runs
// Without an AudioSystem the audio components are left out, which the issues tell once for each type
// Into a scene without entities ids, name indices and settings are those of the file. Into one with entities everything
// gets new ids and the settings of the scene stay, which SceneLoadContext::isAdditive asks for in both cases
class SceneFile
{
public:
	static constexpr std::uint32_t version = 1;

public:
	// the library gives assets their ids, the shared one if null. Materials with the names of 'leftOutMaterials' are not
	// written, such as ones which an editor added for an object which is gone again
	static SceneSaveResult Save(const Scene& scene, const AssetLibrary* library = nullptr,
		const std::unordered_set<std::string>* leftOutMaterials = nullptr);

	// throws for damaged data, the scene then has none of the loaded entities after its next update.
	// Values which are refused and assets which are gone only leave out what has them, which the issues tell
	static SceneLoadResult Load(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context = {});

public: // files of AssetType::Scene
	static SceneSaveResult SaveToFile(const Scene& scene, const std::filesystem::path& path, const AssetLibrary* library = nullptr,
		const std::unordered_set<std::string>* leftOutMaterials = nullptr);
	static SceneLoadResult LoadFromFile(Scene& scene, const std::filesystem::path& path, const SceneLoadContext& context = {});

public: // imported scenes, from the library of the context or the shared one
	static SceneLoadResult LoadAsset(Scene& scene, std::string_view path, const SceneLoadContext& context = {}); // path of the source
	static SceneLoadResult LoadAsset(Scene& scene, AssetId id, const SceneLoadContext& context = {});

	// throws unless the content can be read to its end, which needs no component types. For the importer.
	// True for the content of a scene, false for that of a prefab, which has to have one root
	static bool CheckContent(std::span<const std::byte> data);

private:
	friend class Prefab;
	friend class SceneFragment;

	// the whole scene, with an entity the content of a prefab of it and its children, or some entities for a SceneFragment
	static SceneSaveResult Write(const Scene& scene, Entity prefabRoot, const AssetLibrary* library, FragmentContent* fragment = nullptr,
		const std::unordered_set<std::string>* leftOutMaterials = nullptr);
	static SceneLoadResult LoadNamed(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context, const std::string& name);
	static SceneLoadResult LoadContent(Scene& scene, SceneContent& content, const SceneLoadContext& context, const std::string& name);
};
