#pragma once
#include "Includes/CppIncludes.h"
#include "Material.h"
#include "Ecs/Entity.h"

class Graphics;
class Scene;

struct aiScene;
struct aiNode;
struct aiMesh;
struct aiMaterial;

class ModelImporter
{
public:
	// returns the root entity, null for .fbx files. Files with bones or animations get a root with an AnimatorComponent
	static Entity AddModelFromFile(Graphics& graphics, const char* path, float scale, Scene& scene);

	// several copies, which reads the file once. Empty for .fbx files
	static std::vector<Entity> AddModelsFromFile(Graphics& graphics, const char* path, float scale, unsigned int count, Scene& scene);

private:
	// entities of the files with bones or animations: the root, and below it one entity for each node with meshes
	static void AddAnimatedModels(Graphics& graphics, Scene& scene, const aiScene& importedScene, const std::string& filePath, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count);

	static void ProcessLights(Graphics& graphics, Scene& scene, const aiScene& importedScene);
	static void ProcessCameras(Graphics& graphics, Scene& scene, const aiScene& importedScene);
	static void ProcessMaterials(Graphics& graphics, Scene& scene, const aiScene& importedScene, const std::string& filePath, const std::string& modelName);
	// returns the entity of the node
	static Entity PushModel(Graphics& graphics, Scene& scene, const std::string& modelName, float scale, aiNode* node, aiMesh** meshes, aiMaterial** materials, const std::string& path, Entity parent);

private:
	static std::shared_ptr<Material> ProcessMaterial(Graphics& graphics, aiMaterial* material, const std::string& filePath);
	static MaterialProperties::MaterialProperties ProcessMaterialProperties(aiMaterial* material);
};