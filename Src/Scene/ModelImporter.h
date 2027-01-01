#pragma once
#include "Includes/CppIncludes.h"
#include "Assets/AssetId.h"
#include "Ecs/Entity.h"

class Graphics;
class Scene;
struct ModelData;

class ModelImporter
{
public:
	// loads the imported model of a source path, from the shared asset library. Returns the root entity. Files with bones or animations get a root with an AnimatorComponent.
	// Without graphics the entities get no meshes and no materials are made, everything else is the same
	static Entity AddModelFromFile(Graphics* graphics, const char* path, float scale, Scene& scene);

	// several copies, which loads the model once
	static std::vector<Entity> AddModelsFromFile(Graphics* graphics, const char* path, float scale, unsigned int count, Scene& scene);

public: // also for scene files, so that loaded meshes are shared with added ones
	// the file name with its extension, which the names of the materials start with
	static std::string GetModelName(const std::string& path);

	// of the material in the scene, which models of the same file name share
	static std::string GetMaterialName(const ModelData& model, const std::string& modelName, std::uint32_t mesh, bool isSkinned);

	// the same for every copy and load of one file at one scale, so they share their geometry
	static std::string GetGeometryKey(AssetId asset, float scale, std::uint32_t mesh);

	// the palette indices of a skinned mesh depend on the node, so it is part of the key
	static std::string GetSkinnedGeometryKey(AssetId asset, float scale, std::uint32_t node, std::uint32_t mesh);

	// the materials of the model which the scene doesn't have yet, with the variants for skinned nodes
	static void AddMaterials(Graphics& graphics, Scene& scene, const ModelData& model, const std::string& path);

private:
	// entities of the models with bones or animations: the root, and below it one entity for each node with meshes
	static void AddAnimatedModels(Graphics* graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count);

	static void ProcessLights(Graphics* graphics, Scene& scene, const ModelData& model);
	static void ProcessCameras(Graphics* graphics, Scene& scene, const ModelData& model);
	// entities of a static model, returns the one of its root node
	static Entity PushModel(Graphics* graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path);
};
