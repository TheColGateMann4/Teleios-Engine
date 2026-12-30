#include "ModelImporter.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Macros/ErrorMacros.h"

#include "Scene.h"
#include "EntityFactory.h"
#include "ModelMesh.h"
#include "Components/HierarchyComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/ModelComponent.h"
#include "Components/TransformComponent.h"

#include <assimp/Importer.hpp>      // C++ importer interface
#include <assimp/scene.h>           // Output data structure
#include <assimp/postprocess.h>     // Post processing flags

Entity ModelImporter::AddModelFromFile(Graphics& graphics, const char* path, float scale, Scene& scene)
{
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

#ifdef _DEBUG
	std::string targetFile = "../../" + filePath + fileName;
#else
	std::string targetFile = filePath + fileName;
#endif

	if(strcmp(fileExtension.c_str(), ".obj") == 0 || strcmp(fileExtension.c_str(), ".gltf") == 0)
	{
		Assimp::Importer importer;

		const aiScene* modelScene = importer.ReadFile(targetFile.c_str(),
			aiProcess_ConvertToLeftHanded |
			aiProcess_Triangulate |
			aiProcess_SortByPType |
			aiProcess_GenNormals |
			aiProcess_CalcTangentSpace |
			aiProcess_GenUVCoords |
			aiProcess_OptimizeMeshes |
			aiProcess_ValidateDataStructure
		);

		THROW_INTERNAL_ERROR_IF(importer.GetErrorString(), modelScene == nullptr);

		std::string modelName = modelScene->GetShortFilename(path);

		ProcessCameras(graphics, scene, *modelScene);
		ProcessLights(graphics, scene, *modelScene);
		ProcessMaterials(graphics, scene, *modelScene, filePath, modelName);

		return PushModel(graphics, scene, modelName, scale, modelScene->mRootNode, modelScene->mMeshes, modelScene->mMaterials, path, Entity{});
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

	return {};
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
		std::shared_ptr<Material> material = ProcessMaterial(graphics, importedMaterial, filePath);

		scene.AddMaterial(materialName, std::move(material));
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


	(void)material->Get(AI_MATKEY_COLOR_AMBIENT, resultPropeties.ambient); // we can ignore if the function succeded since we have this member initialized

	(void)material->Get(AI_MATKEY_COLOR_DIFFUSE, resultPropeties.albedo);

	(void)material->Get(AI_MATKEY_COLOR_SPECULAR, resultPropeties.specularColor);

	(void)material->Get(AI_MATKEY_COLOR_REFLECTIVE, resultPropeties.reflective);


	if (resultPropeties.materialWorkflow != MaterialProperties::MaterialWorkflow::metalnessRoughness)
	{
		if (material->Get(AI_MATKEY_SHININESS, resultPropeties.specular) != aiReturn_SUCCESS || resultPropeties.specular == 0.0f)
		{
			resultPropeties.specular = 1.0f;
		}

		if (material->Get(AI_MATKEY_SHININESS_STRENGTH, resultPropeties.glosiness) != aiReturn_SUCCESS || resultPropeties.glosiness == 0.0f)
		{
			resultPropeties.glosiness = 1.0f;
		}
	}

	(void)material->Get(AI_MATKEY_TWOSIDED, resultPropeties.twoSided);

	(void)material->Get(AI_MATKEY_OPACITY, resultPropeties.opacity);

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
