#include "ModelImporter.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Macros/ErrorMacros.h"

#include "Scene.h"
#include "EntityFactory.h"
#include "ModelMesh.h"
#include "Material.h"
#include "Animation/AnimationSets.h"
#include "AssetPreparation.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Components/AnimatorComponent.h"
#include "Components/JointAttachmentComponent.h"
#include "Components/SkinComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/MeshSourceComponent.h"
#include "Components/ModelComponent.h"
#include "Components/TransformComponent.h"

#include <format>

namespace
{
	MeshSource CreateSource(const char* path, float scale, const ModelData& model, std::uint32_t node, std::uint32_t mesh)
	{
		MeshSource source;
		source.type = MeshSourceType::ModelMesh;
		source.path = path;
		source.importScale = scale;
		source.node = node;
		source.nodeName = model.nodes[node].name;
		source.mesh = mesh;

		return source;
	}
}

Entity ModelImporter::AddModelFromFile(Graphics* graphics, const char* path, float scale, Scene& scene)
{
	const std::vector<Entity> roots = AddModelsFromFile(graphics, path, scale, 1, scene);

	return roots.empty() ? Entity{} : roots.front();
}

std::vector<Entity> ModelImporter::AddModelsFromFile(Graphics* graphics, const char* path, float scale, unsigned int count, Scene& scene)
{
	std::vector<Entity> roots;
	roots.reserve(count);

	THROW_INTERNAL_ERROR_IF("There was no extension given in model file name", std::string_view(path).rfind('.') == std::string_view::npos);

	// the id is the same for every spelling of the path
	const AssetId asset = AssetLibrary::GetShared().Require(path, AssetType::Model);

	// materials, vertices and textures are prepared by jobs and waited for
	AssetPreparation preparation;

	if (JobSystem* jobs = scene.GetJobSystem(); jobs != nullptr && graphics != nullptr)
	{
		preparation = AssetPreparation::PrepareModel(*jobs, { graphics }, path, scale, {}, JobPriority::Normal);
		preparation.Wait();
	}

	const std::shared_ptr<const ModelData> loaded = ModelContent::LoadShared(path);
	const ModelData& model = *loaded;

	const std::string modelName = GetModelName(path);

	for (unsigned int i = 0; i < count; i++)
	{
		ProcessCameras(graphics, scene, model);
		ProcessLights(graphics, scene, model);
	}

	if (graphics != nullptr)
		AddMaterials(*graphics, scene, model, path);

	if (model.animations)
		AddAnimatedModels(graphics, scene, model, asset, modelName, scale, path, roots, count);
	else
		for (unsigned int i = 0; i < count; i++)
			roots.push_back(PushModel(graphics, scene, model, asset, modelName, scale, path));

	return roots;
}

std::string ModelImporter::GetModelName(const std::string& path)
{
	return path.substr(path.find_last_of("/\\") + 1);
}

std::string ModelImporter::GetMaterialName(const ModelData& model, const std::string& modelName, std::uint32_t mesh, bool isSkinned)
{
	std::string name = modelName + '@' + model.materials.at(model.meshes.at(mesh).material).name;

	if (isSkinned)
		name += "#skinned";

	return name;
}

std::string ModelImporter::GetGeometryKey(AssetId asset, float scale, std::uint32_t mesh)
{
	return std::format("{}#{}#{}", asset.ToString(), scale, mesh);
}

std::string ModelImporter::GetSkinnedGeometryKey(AssetId asset, float scale, std::uint32_t node, std::uint32_t mesh)
{
	return std::format("{}#{}#{}#{}", asset.ToString(), scale, node, mesh);
}

void ModelImporter::AddMaterials(Graphics& graphics, Scene& scene, const ModelData& model, const std::string& path)
{
	// the folder of the maps
	const size_t slash = path.find_last_of("/\\");
	const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
	const std::string modelName = GetModelName(path);

	// there already if the model was added before, so another one would only take constant buffer space
	for (const ModelMaterialData& material : model.materials)
	{
		const std::string name = modelName + '@' + material.name;

		if (!scene.HasMaterial(name))
			scene.AddMaterial(name, std::make_shared<Material>(graphics, folder, material.properties), true);
	}

	// all meshes of a skinned node are skinned, the ones without bones follow the node
	for (std::uint32_t node = 0; node < model.nodes.size(); node++)
	{
		if (!model.skins.contains(node))
			continue;

		for (const std::uint32_t mesh : model.nodes[node].meshes)
		{
			const std::string name = GetMaterialName(model, modelName, mesh, true);

			if (!scene.HasMaterial(name))
				scene.AddMaterial(name, std::make_shared<Material>(graphics, folder, model.materials[model.meshes[mesh].material].properties, true), true);
		}
	}
}

void ModelImporter::AddAnimatedModels(Graphics* graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count)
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
			meshNode.materials.push_back(GetMaterialName(model, modelName, mesh, meshNode.isSkinned));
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

			MeshSourceComponent sources;
			sources.meshes.reserve(node.meshes.size());

			for (std::uint32_t i = 0; i < node.meshes.size(); i++)
				sources.meshes.push_back(CreateSource(path, scale, model, meshNode.joint, i));

			registry.Add<MaterialComponent>(entity).materials = meshNode.materials;
			registry.Add<MeshSourceComponent>(entity, std::move(sources));

			if (graphics != nullptr)
			{
				MeshComponent mesh;
				mesh.meshes.reserve(node.meshes.size());

				for (size_t i = 0; i < node.meshes.size(); i++)
				{
					const std::uint32_t meshIndex = node.meshes[i];
					const MeshData& meshData = model.meshes[meshIndex];

					if (meshNode.isSkinned)
						mesh.meshes.push_back(ModelMesh::BuildSkinned(*graphics, entity, meshData, scale, meshNode.skin.meshes[i],
							GetSkinnedGeometryKey(asset, scale, meshNode.joint, meshIndex)));
					else
						mesh.meshes.push_back(ModelMesh::Build(*graphics, entity, meshData, scale, GetGeometryKey(asset, scale, meshIndex)));
				}

				registry.Add<MeshComponent>(entity, std::move(mesh));
			}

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

void ModelImporter::ProcessLights(Graphics* graphics, Scene& scene, const ModelData& model)
{
	for (const ModelPointLightData& light : model.pointLights)
	{
		if (graphics != nullptr)
			EntityFactory::CreatePointLight(*graphics, scene, light.position, light.color);
		else
			EntityFactory::CreatePointLight(scene, light.position, light.color);
	}
}

void ModelImporter::ProcessCameras(Graphics* graphics, Scene& scene, const ModelData& model)
{
	for (const ModelCameraData& camera : model.cameras)
	{
		CameraSettings cameraSettings = {};
		cameraSettings.fovAngleY = camera.fovAngleY;
		cameraSettings.aspectRatio = camera.aspectRatio;
		cameraSettings.nearZ = camera.nearZ;
		cameraSettings.farZ = camera.farZ;

		if (graphics != nullptr)
			EntityFactory::CreateCamera(*graphics, scene, camera.position, camera.rotation, &cameraSettings);
		else
			EntityFactory::CreateCamera(scene, camera.position, camera.rotation, &cameraSettings);
	}
}

Entity ModelImporter::PushModel(Graphics* graphics, Scene& scene, const ModelData& model, AssetId asset, const std::string& modelName, float scale, const char* path)
{
	Registry& registry = scene.GetRegistry();

	std::vector<Entity> entities;
	entities.reserve(model.nodes.size());

	for (std::uint32_t nodeIndex = 0; nodeIndex < model.nodes.size(); nodeIndex++)
	{
		const ModelNodeData& node = model.nodes[nodeIndex];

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
			MaterialComponent material;
			MeshSourceComponent sources;

			material.materials.reserve(node.meshes.size());
			sources.meshes.reserve(node.meshes.size());

			for (std::uint32_t i = 0; i < node.meshes.size(); i++)
			{
				material.materials.push_back(GetMaterialName(model, modelName, node.meshes[i], false));
				sources.meshes.push_back(CreateSource(path, scale, model, nodeIndex, i));
			}

			registry.Add<MaterialComponent>(entity, std::move(material));
			registry.Add<MeshSourceComponent>(entity, std::move(sources));

			if (graphics != nullptr)
			{
				MeshComponent mesh;
				mesh.meshes.reserve(node.meshes.size());

				for (const std::uint32_t meshIndex : node.meshes)
					mesh.meshes.push_back(ModelMesh::Build(*graphics, entity, model.meshes[meshIndex], scale, GetGeometryKey(asset, scale, meshIndex)));

				registry.Add<MeshComponent>(entity, std::move(mesh));
			}
		}

		if (node.parent != ModelNodeData::noParent)
			scene.SetParent(entity, entities[node.parent]);
	}

	return entities.front();
}
