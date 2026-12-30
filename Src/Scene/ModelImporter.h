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
	static Entity AddModelFromFile(Graphics& graphics, const char* path, float scale, Scene& scene);

private:
	static void ProcessLights(Graphics& graphics, Scene& scene, const aiScene& importedScene);
	static void ProcessCameras(Graphics& graphics, Scene& scene, const aiScene& importedScene);
	static void ProcessMaterials(Graphics& graphics, Scene& scene, const aiScene& importedScene, const std::string& filePath, const std::string& modelName);
	// returns the entity of the node
	static Entity PushModel(Graphics& graphics, Scene& scene, const std::string& modelName, float scale, aiNode* node, aiMesh** meshes, aiMaterial** materials, const std::string& path, Entity parent);

private:
	static std::shared_ptr<Material> ProcessMaterial(Graphics& graphics, aiMaterial* material, const std::string& filePath);
	static MaterialProperties::MaterialProperties ProcessMaterialProperties(aiMaterial* material);
};