#include "ModelReader.h"

#include "Includes/CppIncludes.h"

#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"
#include "Animation/AnimationImporter.h"

#include <assimp/scene.h>           // Output data structure
#include <assimp/GltfMaterial.h>

#include <algorithm>
#include <set>

namespace
{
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

	MaterialProperties::MaterialProperties ProcessMaterialProperties(aiMaterial* material)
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

	MeshData ReadMesh(const aiMesh& mesh)
	{
		static_assert(sizeof(aiVector3D) == sizeof(DirectX::XMFLOAT3) && sizeof(aiColor4D) == sizeof(DirectX::XMFLOAT4));

		THROW_INTERNAL_ERROR_IF("Model didn't have vertex positions", !mesh.HasPositions());

		const auto copy = [&mesh](std::vector<DirectX::XMFLOAT3>& target, const aiVector3D* source)
			{
				const DirectX::XMFLOAT3* values = reinterpret_cast<const DirectX::XMFLOAT3*>(source);
				target.assign(values, values + mesh.mNumVertices);
			};

		MeshData result;
		result.name = mesh.mName.C_Str();
		result.material = mesh.mMaterialIndex;

		copy(result.positions, mesh.mVertices);

		if (mesh.HasNormals())
			copy(result.normals, mesh.mNormals);

		if (mesh.HasTangentsAndBitangents())
		{
			copy(result.tangents, mesh.mTangents);
			copy(result.bitangents, mesh.mBitangents);
		}

		if (mesh.HasTextureCoords(0))
		{
			result.textureCoords.reserve(mesh.mNumVertices);

			for (unsigned int i = 0; i < mesh.mNumVertices; i++)
				result.textureCoords.push_back({ mesh.mTextureCoords[0][i].x, mesh.mTextureCoords[0][i].y });
		}

		if (mesh.HasVertexColors(0))
		{
			const DirectX::XMFLOAT4* colors = reinterpret_cast<const DirectX::XMFLOAT4*>(mesh.mColors[0]);
			result.colors.assign(colors, colors + mesh.mNumVertices);
		}

		const std::span<const aiFace> faces(mesh.mFaces, mesh.mNumFaces);

		if (std::ranges::all_of(faces, [](const aiFace& face) { return face.mNumIndices == 3; }))
		{
			result.indices.reserve(faces.size() * 3);

			for (const aiFace& face : faces)
				result.indices.insert(result.indices.end(), face.mIndices, face.mIndices + face.mNumIndices);
		}

		return result;
	}

	// materials of a file are told apart by their name, so unnamed ones and repeated names get their index
	void ReadMaterials(const aiScene& scene, ModelData& model)
	{
		std::set<std::string> usedNames;

		for (unsigned int i = 0; i < scene.mNumMaterials; i++)
		{
			std::string name = scene.mMaterials[i]->GetName().C_Str();

			if (name.empty() || usedNames.contains(name))
				name += '#' + std::to_string(i);

			// a material of the file may be named like that
			while (!usedNames.insert(name).second)
				name += '#' + std::to_string(i);

			model.materials.push_back({ std::move(name), ProcessMaterialProperties(scene.mMaterials[i]) });
		}
	}

	void ReadLights(const aiScene& scene, ModelData& model)
	{
		for (unsigned int i = 0; i < scene.mNumLights; i++)
		{
			const aiLight& light = *scene.mLights[i];

			if (light.mType == aiLightSource_POINT)
			{
				ModelPointLightData& result = model.pointLights.emplace_back();
				result.position = { light.mPosition.x, light.mPosition.y, light.mPosition.z };
				result.color = { light.mColorDiffuse.r, light.mColorDiffuse.g, light.mColorDiffuse.b };

				// mAttenuationConstant
				// mAttenuationLinear
				// mAttenuationQuadratic
			}

			// mDirection
			// mAngleInnerCone
			// mAngleOuterCone
		}
	}

	void ReadCameras(const aiScene& scene, ModelData& model)
	{
		for (unsigned int i = 0; i < scene.mNumCameras; i++)
		{
			const aiCamera& camera = *scene.mCameras[i];

			ModelCameraData& result = model.cameras.emplace_back();
			result.position = { camera.mPosition.x, camera.mPosition.y, camera.mPosition.z };
			result.rotation = { camera.mLookAt.x, camera.mLookAt.y, camera.mLookAt.z };
			result.fovAngleY = camera.mHorizontalFOV;
			result.aspectRatio = camera.mAspect == 0.0f ? 1.0f : camera.mAspect;
			result.nearZ = camera.mClipPlaneNear;
			result.farZ = camera.mClipPlaneFar;
		}
	}

	void ReadNodes(const aiScene& scene, const std::vector<const aiNode*>& nodes, ModelData& model)
	{
		std::unordered_map<const aiNode*, std::uint32_t> indices;

		for (const aiNode* node : nodes)
		{
			indices.emplace(node, static_cast<std::uint32_t>(model.nodes.size()));

			ModelNodeData& result = model.nodes.emplace_back();
			result.name = node->mName.C_Str();

			if (node != scene.mRootNode)
				result.parent = indices.at(node->mParent);

			// assimp matrices are for column vectors
			DirectX::XMStoreFloat4x4(&result.transform,
				DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(reinterpret_cast<const DirectX::XMFLOAT4X4*>(&node->mTransformation))));

			for (unsigned int i = 0; i < node->mNumMeshes; i++)
				if (!model.meshes.at(node->mMeshes[i]).indices.empty())
					result.meshes.push_back(node->mMeshes[i]);
		}
	}

	void ReadSkins(const aiScene& scene, const std::vector<const aiNode*>& nodes, const std::string& path, ModelData& model)
	{
		const Skeleton& skeleton = model.animations->skeleton;
		const std::unordered_map<std::uint32_t, NodeSkin> sharedSkins = AnimationImporter::LoadSharedSkins(path, skeleton, 1.0f);

		for (std::uint32_t joint = 0; joint < nodes.size(); joint++)
		{
			std::vector<const aiMesh*> meshes;

			for (const std::uint32_t mesh : model.nodes[joint].meshes)
				meshes.push_back(scene.mMeshes[mesh]);

			if (std::ranges::none_of(meshes, [](const aiMesh* mesh) { return mesh->mNumBones > 0; }))
				continue;

			const auto shared = sharedSkins.find(joint);

			model.skins.emplace(joint, AnimationImporter::BuildSkin(meshes, skeleton, joint, 1.0f,
				shared == sharedSkins.end() ? nullptr : &shared->second));
		}
	}
}

ModelData ModelReader::Read(const std::string& path)
{
	const ModelFile file(ContentPaths::ResolveAsset(path));
	const aiScene& scene = file.GetScene();

	ModelData model;

	model.meshes.reserve(scene.mNumMeshes);

	for (unsigned int i = 0; i < scene.mNumMeshes; i++)
		model.meshes.push_back(ReadMesh(*scene.mMeshes[i]));

	ReadMaterials(scene, model);
	ReadLights(scene, model);
	ReadCameras(scene, model);

	const std::vector<const aiNode*> nodes = AnimationImporter::GetJointNodes(scene);

	ReadNodes(scene, nodes, model);

	if (IsAnimated(scene))
	{
		model.animations = std::make_shared<const AnimationSet>(AnimationImporter::ReadAnimationSet(scene, path));
		ReadSkins(scene, nodes, path, model);
	}

	return model;
}
