#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/ModelData.h"
#include "Scene/SceneAssets.h"

#include <span>

class Graphics;
struct ComponentLoadContext;

// what one load of a scene file knows about models: each is read once, however many entities use it
class SceneModelLoad
{
public:
	// the assets of the load, which have to outlive this
	explicit SceneModelLoad(SceneAssets& assets);

	SceneModelLoad(const SceneModelLoad&) = delete;
	SceneModelLoad& operator=(const SceneModelLoad&) = delete;

public:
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
		bool hasMaterials = false;
	};

private:
	Model& GetModel(const std::string& path);
	void CreateEntityMeshes(Graphics& graphics, ComponentLoadContext& context, Entity entity);

private:
	SceneAssets& m_assets;
	std::map<std::string, Model> m_models; // by the key of the path
	std::map<std::string, std::string> m_renamedModels; // saved file name to the current one
};
