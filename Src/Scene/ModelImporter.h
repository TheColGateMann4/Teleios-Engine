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
	// loads the imported model of a source path, from the shared asset library. Returns the root entity. Files with bones or animations get a root with an AnimatorComponent
	static Entity AddModelFromFile(Graphics& graphics, const char* path, float scale, Scene& scene);

	// several copies, which loads the model once
	static std::vector<Entity> AddModelsFromFile(Graphics& graphics, const char* path, float scale, unsigned int count, Scene& scene);

private:
	// entities of the models with bones or animations: the root, and below it one entity for each node with meshes
	static void AddAnimatedModels(Graphics& graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& filePath, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count);

	static void ProcessLights(Graphics& graphics, Scene& scene, const ModelData& model);
	static void ProcessCameras(Graphics& graphics, Scene& scene, const ModelData& model);
	static void ProcessMaterials(Graphics& graphics, Scene& scene, const ModelData& model, const std::string& filePath, const std::string& modelName);
	// entities of a static model, returns the one of its root node
	static Entity PushModel(Graphics& graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path);
};