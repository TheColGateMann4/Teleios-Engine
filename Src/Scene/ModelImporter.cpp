#include "ModelImporter.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Macros/ErrorMacros.h"

#include "Scene.h"
#include "EntityFactory.h"
#include "ModelMesh.h"
#include "Material.h"
#include "Animation/AnimationSets.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Components/AnimatorComponent.h"
#include "Components/JointAttachmentComponent.h"
#include "Components/SkinComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/ModelComponent.h"
#include "Components/TransformComponent.h"

#include <format>

namespace
{
	// of the material in the scene, which models of the same file name share
	std::string GetMaterialName(const ModelData& model, const std::string& modelName, std::uint32_t mesh)
	{
		return modelName + '@' + model.materials.at(model.meshes.at(mesh).material).name;
	}

	// the same for every copy and load of one file at one scale, so they share their geometry
	std::string GetGeometryKey(AssetId asset, float scale, std::uint32_t mesh)
	{
		return std::format("{}#{}#{}", asset.ToString(), scale, mesh);
	}
}

Entity ModelImporter::AddModelFromFile(Graphics& graphics, const char* path, float scale, Scene& scene)
{
	const std::vector<Entity> roots = AddModelsFromFile(graphics, path, scale, 1, scene);

	return roots.empty() ? Entity{} : roots.front();
}

std::vector<Entity> ModelImporter::AddModelsFromFile(Graphics& graphics, const char* path, float scale, unsigned int count, Scene& scene)
{
	std::vector<Entity> roots;
	roots.reserve(count);

	std::string filePath = path;

	// setting file path
	{
		size_t lastDotPosition = filePath.rfind('.');

		if (lastDotPosition == std::string::npos)
			THROW_INTERNAL_ERROR("There was no extension given in model file name");

		size_t lastSlashPosition = filePath.rfind('\\');

		if (lastSlashPosition == std::string::npos)
			lastSlashPosition = filePath.rfind('/');

		if (lastSlashPosition == std::string::npos)
			lastSlashPosition = 0;
		else
			lastSlashPosition++;

		filePath = std::string(filePath.begin(), filePath.begin() + lastSlashPosition);
	}

	// the id is the same for every spelling of the path
	const AssetId asset = AssetLibrary::GetShared().Require(path, AssetType::Model);
	const ModelData model = ModelContent::Load(path);

	// the file name with its extension
	const std::string modelName = std::string(path).substr(std::string_view(path).find_last_of("/\\") + 1);

	for (unsigned int i = 0; i < count; i++)
	{
		ProcessCameras(graphics, scene, model);
		ProcessLights(graphics, scene, model);
	}

	ProcessMaterials(graphics, scene, model, filePath, modelName);

	if (model.animations)
		AddAnimatedModels(graphics, scene, model, asset, filePath, modelName, scale, path, roots, count);
	else
		for (unsigned int i = 0; i < count; i++)
			roots.push_back(PushModel(graphics, scene, model, asset, modelName, scale, path));

	return roots;
}

void ModelImporter::AddAnimatedModels(Graphics& graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& filePath, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count)
{
	const std::shared_ptr<const AnimationSet> animations = AnimationSets::Share(path, scale,
		[&model, scale]() { return ScaleAnimationSet(*model.animations, scale); });

	// what all copies of one node with meshes share
	struct MeshNode
	{
		std::uint32_t joint = 0;
		bool isSkinned = false;
		SkinData skin;
		std::vector<std::string> materials;
	};

	std::vector<MeshNode> meshNodes;

	for (std::uint32_t joint = 0; joint < model.nodes.size(); joint++)
	{
		const ModelNodeData& node = model.nodes[joint];

		if (node.meshes.empty())
			continue;

		MeshNode& meshNode = meshNodes.emplace_back();
		meshNode.joint = joint;

		const auto skin = model.skins.find(joint);
		meshNode.isSkinned = skin != model.skins.end();

		if (meshNode.isSkinned)
			meshNode.skin = ScaleSkin(skin->second, scale);

		for (const std::uint32_t mesh : node.meshes)
		{
			std::string materialName = GetMaterialName(model, modelName, mesh);

			// all meshes of a skinned node are skinned, the ones without bones follow the node
			if (meshNode.isSkinned)
			{
				materialName += "#skinned";

				if (!scene.HasMaterial(materialName))
				{
					const MaterialProperties::MaterialProperties& properties = model.materials[model.meshes[mesh].material].properties;
					scene.AddMaterial(materialName, std::make_shared<Material>(graphics, filePath, properties, true), true);
				}
			}

			meshNode.materials.push_back(std::move(materialName));
		}
	}

	Registry& registry = scene.GetRegistry();

	const auto addModelComponent = [&](Entity entity, const std::string& nodeName)
		{
			ModelComponent& component = registry.Add<ModelComponent>(entity);
			component.filePath = path;
			component.importScale = scale;
			component.nodeName = nodeName;
		};

	for (unsigned int copy = 0; copy < count; copy++)
	{
		const Entity root = scene.CreateEntity(modelName);
		addModelComponent(root, model.nodes.front().name);
		registry.Add<AnimatorComponent>(root, AnimatorComponent(animations));
		roots.push_back(root);

		for (const MeshNode& meshNode : meshNodes)
		{
			const ModelNodeData& node = model.nodes[meshNode.joint];

			const Entity entity = scene.CreateEntity(node.name);
			addModelComponent(entity, node.name);

			MeshComponent mesh;
			mesh.meshes.reserve(node.meshes.size());

			for (size_t i = 0; i < node.meshes.size(); i++)
			{
				const std::uint32_t meshIndex = node.meshes[i];
				const MeshData& meshData = model.meshes[meshIndex];

				if (meshNode.isSkinned)
				{
					// the palette indices of a mesh depend on the node, so it is part of the key
					const std::string geometryKey = std::format("{}#{}#{}#{}", asset.ToString(), scale, meshNode.joint, meshIndex);

					mesh.meshes.push_back(ModelMesh::BuildSkinned(graphics, entity, meshData, scale, meshNode.skin.meshes[i], geometryKey));
				}
				else
					mesh.meshes.push_back(ModelMesh::Build(graphics, entity, meshData, scale, GetGeometryKey(asset, scale, meshIndex)));
			}

			registry.Add<MaterialComponent>(entity).materials = meshNode.materials;
			registry.Add<MeshComponent>(entity, std::move(mesh));

			scene.SetParent(entity, root);

			if (meshNode.isSkinned)
			{
				SkinComponent& skin = registry.Add<SkinComponent>(entity);
				skin.animator = root;
				skin.palette = meshNode.skin.palette;
				skin.jointBounds = meshNode.skin.jointBounds;
			}
			else
			{
				JointAttachmentComponent& attachment = registry.Add<JointAttachmentComponent>(entity);
				attachment.animator = root;
				attachment.joint = meshNode.joint;
			}
		}
	}
}

void ModelImporter::ProcessLights(Graphics& graphics, Scene& scene, const ModelData& model)
{
	for (const ModelPointLightData& light : model.pointLights)
		EntityFactory::CreatePointLight(graphics, scene, light.position, light.color);
}

void ModelImporter::ProcessCameras(Graphics& graphics, Scene& scene, const ModelData& model)
{
	for (const ModelCameraData& camera : model.cameras)
	{
		CameraSettings cameraSettings = {};
		cameraSettings.fovAngleY = camera.fovAngleY;
		cameraSettings.aspectRatio = camera.aspectRatio;
		cameraSettings.nearZ = camera.nearZ;
		cameraSettings.farZ = camera.farZ;

		EntityFactory::CreateCamera(graphics, scene, camera.position, camera.rotation, &cameraSettings);
	}
}

void ModelImporter::ProcessMaterials(Graphics& graphics, Scene& scene, const ModelData& model, const std::string& filePath, const std::string& modelName)
{
	for (const ModelMaterialData& material : model.materials)
	{
		const std::string materialName = modelName + '@' + material.name;

		// there already if the model was added before, so another one would only take constant buffer space
		if (!scene.HasMaterial(materialName))
			scene.AddMaterial(materialName, std::make_shared<Material>(graphics, filePath, material.properties), true);
	}
}

Entity ModelImporter::PushModel(Graphics& graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path)
{
	Registry& registry = scene.GetRegistry();

	std::vector<Entity> entities;
	entities.reserve(model.nodes.size());

	for (const ModelNodeData& node : model.nodes)
	{
		const Entity entity = scene.CreateEntity(node.name);
		entities.push_back(entity);

		registry.Get<TransformComponent>(entity).SetFromMatrix(DirectX::XMLoadFloat4x4(&node.transform), { 0.0f, 0.0f, 0.0f }, scale);

		{
			ModelComponent& component = registry.Add<ModelComponent>(entity);
			component.filePath = path;
			component.importScale = scale;
			component.nodeName = node.name;
		}

		if (!node.meshes.empty())
		{
			MeshComponent mesh;
			MaterialComponent material;

			mesh.meshes.reserve(node.meshes.size());
			material.materials.reserve(node.meshes.size());

			for (const std::uint32_t meshIndex : node.meshes)
			{
				mesh.meshes.push_back(ModelMesh::Build(graphics, entity, model.meshes[meshIndex], scale, GetGeometryKey(asset, scale, meshIndex)));
				material.materials.push_back(GetMaterialName(model, modelName, meshIndex));
			}

			registry.Add<MaterialComponent>(entity, std::move(material));
			registry.Add<MeshComponent>(entity, std::move(mesh));
		}

		if (node.parent != ModelNodeData::noParent)
			scene.SetParent(entity, entities[node.parent]);
	}

	return entities.front();
}
