#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/ModelData.h"
#include "Scene/SceneAssets.h"

#include <span>

class Graphics;
struct ComponentLoadContext;

// what the loads of one content know about models: each is read once, however many entities use it
class SceneModelLoad
{
public:
	SceneModelLoad() = default;

	SceneModelLoad(const SceneModelLoad&) = delete;
	SceneModelLoad& operator=(const SceneModelLoad&) = delete;

public:
	// before each load, with its assets, which have to outlive it
	void Begin(SceneAssets& assets);

	// the current path of a saved model. Remembers a renamed file, since the names of materials start with the name of the file
	std::string ResolveModel(const AssetPath& model);

	// throws with the reason if the model can't be loaded, also on the next calls
	std::shared_ptr<const ModelData> Require(const std::string& path);

	// meshes and materials of the entities with a MeshSourceComponent. A mesh which can't be made is reported
	// and removed, together with its source, its material and its place in the levels of detail
	void CreateMeshes(Graphics& graphics, ComponentLoadContext& context, std::span<const Entity> entities);

private:
	struct Model
	{
		std::shared_ptr<const ModelData> data;
		std::string error; // why there is no data
		std::map<std::uint32_t, SkinData> skins; // scaled, by node and import scale
		float skinScale = 0.0f;
		bool hasMaterials = false; // of the scene of this load
	};

private:
	Model& GetModel(const std::string& path);
	void CreateEntityMeshes(Graphics& graphics, ComponentLoadContext& context, Entity entity);

private:
	SceneAssets* m_pAssets = nullptr;
	std::map<std::string, Model> m_models; // by the key of the path
	std::map<std::string, std::string> m_renamedModels; // saved file name to the current one
};
