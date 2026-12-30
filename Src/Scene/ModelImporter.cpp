#include "ModelImporter.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"

#include "Scene.h"
#include "EntityFactory.h"
#include "ModelMesh.h"
#include "Animation/AnimationImporter.h"
#include "Components/AnimatorComponent.h"
#include "Components/JointAttachmentComponent.h"
#include "Components/SkinComponent.h"
#include "Components/HierarchyComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/ModelComponent.h"
#include "Components/TransformComponent.h"

#include <assimp/Importer.hpp>      // C++ importer interface
#include <assimp/scene.h>           // Output data structure
#include <assimp/postprocess.h>     // Post processing flags
#include <assimp/GltfMaterial.h>

namespace
{
	bool IsSkinned(const aiScene& scene, const aiNode& node)
	{
		for (unsigned int i = 0; i < node.mNumMeshes; i++)
			if (scene.mMeshes[node.mMeshes[i]]->mNumBones > 0)
				return true;

		return false;
	}

	bool IsAnimated(const aiScene& scene)
	{
		if (scene.mNumAnimations > 0)
			return true;

		for (unsigned int i = 0; i < scene.mNumMeshes; i++)
			if (scene.mMeshes[i]->mNumBones > 0)
				return true;

		return false;
	}

	// base color of PBR materials, diffuse color of the others
	bool GetBaseColor(const aiMaterial& material, aiColor4D& color)
	{
		return material.Get(AI_MATKEY_BASE_COLOR, color) == aiReturn_SUCCESS || material.Get(AI_MATKEY_COLOR_DIFFUSE, color) == aiReturn_SUCCESS;
	}

	// glossiness of the Blinn-Phong exponent of OBJ materials
	float GetGlossinessFromShininess(const aiMaterial& material)
	{
		float shininess = 0.0f;
		(void)material.Get(AI_MATKEY_SHININESS, shininess); // stays 0 without one

		return 1.0f - std::sqrt(2.0f / ((std::max)(shininess, 0.0f) + 2.0f));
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
	std::string fileName;
	std::string fileExtension;

	// setting file path and name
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

		fileExtension = std::string(filePath.begin() + lastDotPosition, filePath.end());
		fileName = std::string(filePath.begin() + lastSlashPosition, filePath.end());
		filePath = std::string(filePath.begin(), filePath.begin() + lastSlashPosition);
	}

	std::string targetFile = ContentPaths::ResolveAsset(filePath + fileName);

	if(strcmp(fileExtension.c_str(), ".obj") == 0 || strcmp(fileExtension.c_str(), ".gltf") == 0)
	{
		Assimp::Importer importer;

		const aiScene* modelScene = AnimationImporter::ReadScene(importer, targetFile);

		THROW_INTERNAL_ERROR_IF(importer.GetErrorString(), modelScene == nullptr);

		std::string modelName = modelScene->GetShortFilename(path);

		for (unsigned int i = 0; i < count; i++)
		{
			ProcessCameras(graphics, scene, *modelScene);
			ProcessLights(graphics, scene, *modelScene);
		}

		ProcessMaterials(graphics, scene, *modelScene, filePath, modelName);

		if (IsAnimated(*modelScene))
			AddAnimatedModels(graphics, scene, *modelScene, filePath, modelName, scale, path, roots, count);
		else
			for (unsigned int i = 0; i < count; i++)
				roots.push_back(PushModel(graphics, scene, modelName, scale, modelScene->mRootNode, modelScene->mMeshes, modelScene->mMaterials, path, Entity{}));
	}
	else if (strcmp(fileExtension.c_str(), ".fbx") == 0)
	{

	}
	else 
	{
		std::string errorStr = "Invalid file extension was passed, extension: \"";
		errorStr += fileExtension;
		errorStr += "\".";

		THROW_INTERNAL_ERROR(errorStr.c_str());
	}

	return roots;
}

void ModelImporter::AddAnimatedModels(Graphics& graphics, Scene& scene, const aiScene& importedScene, const std::string& filePath, const std::string& modelName, float scale, const char* path, std::vector<Entity>& roots, unsigned int count)
{
	const std::shared_ptr<const AnimationSet> animations = AnimationImporter::LoadAnimationSet(path, scale, &importedScene);
	const std::vector<const aiNode*> nodes = AnimationImporter::GetJointNodes(importedScene);

	// what all copies of one node with meshes share
	struct MeshNode
	{
		std::uint32_t joint = 0;
		bool isSkinned = false;
		SkinData skin;
		std::vector<std::string> materials;
	};

	std::vector<MeshNode> meshNodes;

	for (std::uint32_t joint = 0; joint < nodes.size(); joint++)
	{
		const aiNode& node = *nodes[joint];

		if (node.mNumMeshes == 0)
			continue;

		MeshNode& meshNode = meshNodes.emplace_back();
		meshNode.joint = joint;
		meshNode.isSkinned = IsSkinned(importedScene, node);

		std::vector<const aiMesh*> meshes;

		for (unsigned int i = 0; i < node.mNumMeshes; i++)
		{
			const aiMesh* mesh = importedScene.mMeshes[node.mMeshes[i]];
			aiMaterial* material = importedScene.mMaterials[mesh->mMaterialIndex];
			std::string materialName = modelName + '@' + material->GetName().C_Str();

			meshes.push_back(mesh);

			// all meshes of a skinned node are skinned, the ones without bones follow the node
			if (meshNode.isSkinned)
			{
				materialName += "#skinned";

				if (!scene.HasMaterial(materialName))
				{
					scene.AddMaterial(materialName, std::make_shared<Material>(graphics, filePath, ProcessMaterialProperties(material), true));
				}
			}

			meshNode.materials.push_back(std::move(materialName));
		}

		if (meshNode.isSkinned)
			meshNode.skin = AnimationImporter::BuildSkin(meshes, animations->skeleton, joint, scale);
	}

	Registry& registry = scene.GetRegistry();

	const auto addModelComponent = [&](Entity entity, const std::string& nodeName)
		{
			ModelComponent& model = registry.Add<ModelComponent>(entity);
			model.filePath = path;
			model.importScale = scale;
			model.nodeName = nodeName;
		};

	for (unsigned int copy = 0; copy < count; copy++)
	{
		const Entity root = scene.CreateEntity(modelName);
		addModelComponent(root, nodes.front()->mName.C_Str());
		registry.Add<AnimatorComponent>(root, AnimatorComponent(animations));
		roots.push_back(root);

		for (const MeshNode& meshNode : meshNodes)
		{
			const aiNode& node = *nodes[meshNode.joint];
			const std::string nodeName = node.mName.C_Str();

			const Entity entity = scene.CreateEntity(nodeName);
			addModelComponent(entity, nodeName);

			MeshComponent mesh;
			mesh.meshes.reserve(node.mNumMeshes);

			for (unsigned int i = 0; i < node.mNumMeshes; i++)
			{
				aiMesh* targetMesh = importedScene.mMeshes[node.mMeshes[i]];

				if (meshNode.isSkinned)
				{
					// the palette indices of a mesh depend on the node, so it is part of the key
					const std::string geometryKey = std::format("{}#{}#{}#{}", path, scale, meshNode.joint, node.mMeshes[i]);

					mesh.meshes.push_back(ModelMesh::BuildSkinned(graphics, entity, targetMesh, scale, meshNode.skin.meshes[i], geometryKey));
				}
				else
					mesh.meshes.push_back(ModelMesh::Build(graphics, entity, targetMesh, scale));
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

void ModelImporter::ProcessLights(Graphics& graphics, Scene& scene, const aiScene& importedScene)
{
	if (!importedScene.HasLights())
		return;

	std::span<aiLight*> importedLights(importedScene.mLights, importedScene.mNumLights);

	for (auto* importedLight : importedLights)
	{
		if(importedLight->mType == aiLightSource_POINT)
		{
			DirectX::XMFLOAT3 position = { importedLight->mPosition.x, importedLight->mPosition.y, importedLight->mPosition.z };
			DirectX::XMFLOAT3 color = { importedLight->mColorDiffuse.r, importedLight->mColorDiffuse.g, importedLight->mColorDiffuse.b };

			// mAttenuationConstant
			// mAttenuationLinear
			// mAttenuationQuadratic

			EntityFactory::CreatePointLight(graphics, scene, position, color);
		}

		// mDirection
		// mAngleInnerCone
		// mAngleOuterCone
	}
}

void ModelImporter::ProcessCameras(Graphics& graphics, Scene& scene, const aiScene& importedScene)
{
	if (!importedScene.HasCameras())
		return;

	std::span<aiCamera*> importedCameras(importedScene.mCameras, importedScene.mNumCameras);

	for (auto* importedCamera : importedCameras)
	{
		DirectX::XMFLOAT3 position = { importedCamera->mPosition.x, importedCamera->mPosition.y, importedCamera->mPosition.z };
		DirectX::XMFLOAT3 rotation = { importedCamera->mLookAt.x, importedCamera->mLookAt.y, importedCamera->mLookAt.z };

		CameraSettings cameraSettings = {};
		cameraSettings.fovAngleY = importedCamera->mHorizontalFOV;
		cameraSettings.aspectRatio = importedCamera->mAspect == 0.0f ? 1.0f : importedCamera->mAspect;
		cameraSettings.nearZ = importedCamera->mClipPlaneNear;
		cameraSettings.farZ = importedCamera->mClipPlaneFar;

		EntityFactory::CreateCamera(graphics, scene, position, rotation, &cameraSettings);
	}
}

void ModelImporter::ProcessMaterials(Graphics& graphics, Scene& scene, const aiScene& importedScene, const std::string& filePath, const std::string& modelName)
{
	if (!importedScene.HasMaterials())
		return;

	std::span<aiMaterial*> importedMaterials(importedScene.mMaterials, importedScene.mNumMaterials);

	for (auto* importedMaterial : importedMaterials)
	{
		std::string materialName = modelName + '@' + importedMaterial->GetName().C_Str();

		// the first one with a name is kept, so another one would only take constant buffer space
		if (!scene.HasMaterial(materialName))
			scene.AddMaterial(materialName, ProcessMaterial(graphics, importedMaterial, filePath));
	}
}

std::shared_ptr<Material> ModelImporter::ProcessMaterial(Graphics& graphics, aiMaterial* material, const std::string& filePath)
{
	return std::make_shared<Material>(graphics, filePath, ProcessMaterialProperties(material));
}

MaterialProperties::MaterialProperties ModelImporter::ProcessMaterialProperties(aiMaterial* material)
{
	MaterialProperties::MaterialProperties resultPropeties;

	aiString resultTexturePath = {};

	if (material->GetTexture(aiTextureType_DIFFUSE, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		resultPropeties.hasAnyMap = true;

		resultPropeties.hasAlbedoMap = true;
		resultPropeties.albedoMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
	}

	if (material->GetTexture(aiTextureType_NORMALS, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		resultPropeties.hasAnyMap = true;

		resultPropeties.hasNormalMap = true;
		resultPropeties.normalMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
	}

	if (material->GetTexture(aiTextureType_SPECULAR, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		if (resultPropeties.hasMetalnessMap || resultPropeties.hasRoughnessMap)
			THROW_INTERNAL_ERROR("Tried to mix two PBR systems");

		resultPropeties.hasAnyMap = true;

		resultPropeties.hasSpecularMap = true;
		resultPropeties.specularMetalnessMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
		resultPropeties.materialWorkflow = MaterialProperties::MaterialWorkflow::specularGlossiness;
	}

	if (material->GetTexture(aiTextureType_SHININESS, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		if (resultPropeties.hasMetalnessMap || resultPropeties.hasRoughnessMap)
			THROW_INTERNAL_ERROR("Tried to mix two PBR systems");

		resultPropeties.hasAnyMap = true;

		resultPropeties.hasGlosinessMap = true;
		resultPropeties.glosinessRoughnessMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
		resultPropeties.materialWorkflow = MaterialProperties::MaterialWorkflow::specularGlossiness;
	}

	if (material->GetTexture(aiTextureType_METALNESS, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		if (resultPropeties.hasSpecularMap || resultPropeties.hasGlosinessMap)
			THROW_INTERNAL_ERROR("Tried to mix two PBR systems");

		resultPropeties.hasAnyMap = true;

		resultPropeties.hasMetalnessMap = true;
		resultPropeties.specularMetalnessMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
		resultPropeties.materialWorkflow = MaterialProperties::MaterialWorkflow::metalnessRoughness;
	}

	if (material->GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		if (resultPropeties.hasSpecularMap || resultPropeties.hasGlosinessMap)
			THROW_INTERNAL_ERROR("Tried to mix two PBR systems");

		if (resultPropeties.hasMetalnessMap && strcmp(resultPropeties.specularMetalnessMapPath.c_str(), resultTexturePath.C_Str()) == 0)
		{
			resultPropeties.roughnessMetalnessInOneTexture = true;
		}
		else
		{
			resultPropeties.hasAnyMap = true;
			resultPropeties.hasRoughnessMap = true;
			resultPropeties.glosinessRoughnessMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
			resultPropeties.materialWorkflow = MaterialProperties::MaterialWorkflow::metalnessRoughness;
		}
	}

	if (material->GetTexture(aiTextureType_AMBIENT, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		resultPropeties.hasAnyMap = true;

		resultPropeties.hasAmbientMap = true;
		resultPropeties.ambientMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
	}

	if (material->GetTexture(aiTextureType_OPACITY, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		//resultPropeties.hasAnyMap = true;
		//
		//resultPropeties.hasOpacityMap = true;
		//resultPropeties.opacityMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
	}

	if (material->GetTexture(aiTextureType_REFLECTION, 0, &resultTexturePath) == aiReturn_SUCCESS)
	{
		//resultPropeties.hasAnyMap = true;
		//
		//resultPropeties.hasOpacityMap = true;
		//resultPropeties.opacityMapPath = std::string(resultTexturePath.data, resultTexturePath.length);
	}


	if (aiColor3D color; material->Get(AI_MATKEY_COLOR_AMBIENT, color) == aiReturn_SUCCESS)
		resultPropeties.ambient = { color.r, color.g, color.b };

	aiColor4D baseColor(0.0f, 0.0f, 0.0f, 1.0f);

	if (GetBaseColor(*material, baseColor))
		resultPropeties.albedo = { baseColor.r, baseColor.g, baseColor.b };


	if (resultPropeties.materialWorkflow == MaterialProperties::MaterialWorkflow::metalnessRoughness)
	{
		// factors of textured surfaces would have to be multiplied in the shader, so those keep the defaults
		if (!resultPropeties.hasAlbedoMap && !resultPropeties.hasMetalnessMap && !resultPropeties.hasRoughnessMap)
		{
			resultPropeties.reflective = { 1.0f, 1.0f, 1.0f }; // F0 is multiplied by it

			(void)material->Get(AI_MATKEY_METALLIC_FACTOR, resultPropeties.metalness);

			if (material->Get(AI_MATKEY_ROUGHNESS_FACTOR, resultPropeties.roughness) != aiReturn_SUCCESS)
				resultPropeties.roughness = 1.0f - GetGlossinessFromShininess(*material);
		}
	}
	else
	{
		if (material->Get(AI_MATKEY_SHININESS, resultPropeties.specular) != aiReturn_SUCCESS || resultPropeties.specular == 0.0f)
		{
			resultPropeties.specular = 1.0f;
		}

		// used without a glossiness map
		if (material->Get(AI_MATKEY_GLOSSINESS_FACTOR, resultPropeties.glosiness) != aiReturn_SUCCESS)
			resultPropeties.glosiness = GetGlossinessFromShininess(*material);
	}

	(void)material->Get(AI_MATKEY_TWOSIDED, resultPropeties.twoSided);

	(void)material->Get(AI_MATKEY_OPACITY, resultPropeties.opacity);

	// glTF materials are transparent only if they are blended, whatever their alpha is
	if (aiString alphaMode; material->Get(AI_MATKEY_GLTF_ALPHAMODE, alphaMode) == aiReturn_SUCCESS)
	{
		resultPropeties.isTransparent = strcmp(alphaMode.C_Str(), "BLEND") == 0;

		if (resultPropeties.isTransparent)
			resultPropeties.opacity = baseColor.a;
	}
	else
		resultPropeties.isTransparent = resultPropeties.opacity < 1.0f;

	return resultPropeties;
}

Entity ModelImporter::PushModel(Graphics& graphics, Scene& scene, const std::string& modelName, float scale, aiNode* node, aiMesh** meshes, aiMaterial** materials, const std::string& path, Entity parent)
{
	const std::string nodeName(node->mName.data, node->mName.length);

	const Entity entity = scene.CreateEntity(nodeName);
	Registry& registry = scene.GetRegistry();

	// getting transfrom from assimp node
	{
		DirectX::XMMATRIX nodeTransform = DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(reinterpret_cast<DirectX::XMFLOAT4X4*>(&node->mTransformation)));
		registry.Get<TransformComponent>(entity).SetFromMatrix(nodeTransform, { 0.0f, 0.0f, 0.0f }, scale);
	}

	{
		ModelComponent& model = registry.Add<ModelComponent>(entity);
		model.filePath = path;
		model.importScale = scale;
		model.nodeName = nodeName;
	}

	if (node->mNumMeshes > 0)
	{
		MeshComponent mesh;
		MaterialComponent material;

		mesh.meshes.reserve(node->mNumMeshes);
		material.materials.reserve(node->mNumMeshes);

		for (unsigned int meshIndex = 0; meshIndex < node->mNumMeshes; meshIndex++)
		{
			aiMesh* targetMesh = meshes[node->mMeshes[meshIndex]];
			aiString targetMaterialName = materials[targetMesh->mMaterialIndex]->GetName();

			mesh.meshes.push_back(ModelMesh::Build(graphics, entity, targetMesh, scale));
			material.materials.push_back(modelName + '@' + targetMaterialName.C_Str());
		}

		registry.Add<MaterialComponent>(entity, std::move(material));
		registry.Add<MeshComponent>(entity, std::move(mesh));
	}

	if (!parent.IsNull())
		scene.SetParent(entity, parent);

	for (unsigned int childIndex = 0; childIndex < node->mNumChildren; childIndex++)
		PushModel(graphics, scene, modelName, scale, node->mChildren[childIndex], meshes, materials, path, entity);

	return entity;
}
