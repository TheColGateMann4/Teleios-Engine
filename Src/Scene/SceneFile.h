#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/ComponentTypes.h"

#include <cstddef>
#include <filesystem>
#include <span>

class Scene;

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

// saves and loads whole scenes, also without a GPU. What can be saved is told by ComponentTypes.
// Into a scene without entities ids, name indices and settings are those of the file. Into one with entities everything
// gets new ids and the settings of the scene stay
class SceneFile
{
public:
	static constexpr std::uint32_t version = 1;

public:
	static SceneSaveResult Save(const Scene& scene);

	// throws for damaged data, the scene then has none of the loaded entities after its next update
	static SceneLoadResult Load(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context = {});

public: // files of AssetType::Scene
	static SceneSaveResult SaveToFile(const Scene& scene, const std::filesystem::path& path);
	static SceneLoadResult LoadFromFile(Scene& scene, const std::filesystem::path& path, const SceneLoadContext& context = {});

private:
	static void Read(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context, SceneLoadResult& result);
	static SceneLoadResult LoadNamed(Scene& scene, std::span<const std::byte> data, const SceneLoadContext& context, const std::string& name);
};
