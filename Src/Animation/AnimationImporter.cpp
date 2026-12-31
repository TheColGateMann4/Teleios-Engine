#include "AnimationImporter.h"
#include "GltfInterpolation.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"
#include "Scene/FbxImporter.h"
#include "System/ContentPaths.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>

namespace
{
	void CollectNodes(const aiNode* node, std::uint32_t parent, std::vector<const aiNode*>& nodes, std::vector<std::uint32_t>& parents)
	{
		const std::uint32_t index = static_cast<std::uint32_t>(nodes.size());

		nodes.push_back(node);
		parents.push_back(parent);

		for (unsigned int i = 0; i < node->mNumChildren; i++)
			CollectNodes(node->mChildren[i], index, nodes, parents);
	}

	DirectX::XMFLOAT3 ToFloat3(const aiVector3D& value, float scale)
	{
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	DirectX::XMFLOAT4 ToFloat4(const aiQuaternion& value)
	{
		return { value.x, value.y, value.z, value.w };
	}

	AnimationClip ImportClip(const aiAnimation& animation, const Skeleton& skeleton, float scale)
	{
		AnimationClip clip;
		clip.name = animation.mName.C_Str();

		const double ticksPerSecond = animation.mTicksPerSecond > 0.0 ? animation.mTicksPerSecond : 25.0;
		double lastKey = 0.0;

		std::vector<bool> animated(skeleton.GetJointCount(), false);

		auto addKeys = [&](auto& keys, const auto* source, unsigned int count, auto&& convert)
			{
				keys.times.reserve(count);
				keys.values.reserve(count);

				for (unsigned int i = 0; i < count; i++)
				{
					lastKey = std::max(lastKey, source[i].mTime);
					keys.times.push_back(static_cast<float>(source[i].mTime / ticksPerSecond));
					keys.values.push_back(convert(source[i].mValue));
				}
			};

		for (unsigned int i = 0; i < animation.mNumChannels; i++)
		{
			const aiNodeAnim& channel = *animation.mChannels[i];
			const std::uint32_t joint = skeleton.FindJoint(channel.mNodeName.C_Str());

			// with duplicate names only the first joint is animated, by the first channel
			if (joint == Joint::none || animated[joint])
				continue;

			animated[joint] = true;

			JointTrack track;
			track.joint = joint;

			addKeys(track.positions, channel.mPositionKeys, channel.mNumPositionKeys, [scale](const aiVector3D& value) { return ToFloat3(value, scale); });
			addKeys(track.rotations, channel.mRotationKeys, channel.mNumRotationKeys, [](const aiQuaternion& value) { return ToFloat4(value); });
			addKeys(track.scales, channel.mScalingKeys, channel.mNumScalingKeys, [](const aiVector3D& value) { return ToFloat3(value, 1.0f); });

			clip.tracks.push_back(std::move(track));
		}

		clip.duration = static_cast<float>((animation.mDuration > 0.0 ? animation.mDuration : lastKey) / ticksPerSecond);

		return clip;
	}

	std::uint16_t AddPaletteEntry(std::vector<SkinPaletteEntry>& palette, std::vector<BoundingBox>& bounds, std::uint32_t joint, const DirectX::XMFLOAT4X4& inverseBind)
	{
		for (size_t i = 0; i < palette.size(); i++)
			if (palette[i].joint == joint && memcmp(&palette[i].inverseBind, &inverseBind, sizeof(inverseBind)) == 0)
				return static_cast<std::uint16_t>(i);

		THROW_INTERNAL_ERROR_IF("Skin uses too many joints", palette.size() > UINT16_MAX);

		palette.push_back({ joint, inverseBind });
		bounds.emplace_back();

		return static_cast<std::uint16_t>(palette.size() - 1);
	}

	// bone weights of a mesh by vertex, and the vertex of each face corner
	struct MeshWeights
	{
		std::vector<std::vector<std::pair<unsigned int, float>>> vertices; // bone and weight
		std::vector<unsigned int> corners;
	};

	MeshWeights CollectWeights(const aiMesh& mesh)
	{
		MeshWeights result;

		if (mesh.mNumBones == 0)
			return result;

		result.vertices.resize(mesh.mNumVertices);

		for (unsigned int bone = 0; bone < mesh.mNumBones; bone++)
			for (const aiVertexWeight& weight : std::span(mesh.mBones[bone]->mWeights, mesh.mBones[bone]->mNumWeights))
				result.vertices.at(weight.mVertexId).emplace_back(bone, weight.mWeight);

		for (const aiFace& face : std::span(mesh.mFaces, mesh.mNumFaces))
			result.corners.insert(result.corners.end(), face.mIndices, face.mIndices + face.mNumIndices);

		return result;
	}

	// faces and corners keep their order when vertices are split
	void RestoreWeights(aiMesh& mesh, const MeshWeights& source)
	{
		if (mesh.mNumBones == 0)
			return;

		std::vector<std::vector<aiVertexWeight>> bones(mesh.mNumBones);
		std::vector<bool> done(mesh.mNumVertices, false);
		size_t corner = 0;

		for (const aiFace& face : std::span(mesh.mFaces, mesh.mNumFaces))
			for (unsigned int i = 0; i < face.mNumIndices; i++, corner++)
			{
				const unsigned int vertex = face.mIndices[i];

				if (done.at(vertex))
					continue;

				done[vertex] = true;

				for (const auto& [bone, weight] : source.vertices.at(source.corners.at(corner)))
					bones.at(bone).emplace_back(vertex, weight);
			}

		for (unsigned int i = 0; i < mesh.mNumBones; i++)
		{
			aiBone& bone = *mesh.mBones[i];

			delete[] bone.mWeights;
			bone.mNumWeights = static_cast<unsigned int>(bones[i].size());
			bone.mWeights = bones[i].empty() ? nullptr : new aiVertexWeight[bones[i].size()];

			std::ranges::copy(bones[i], bone.mWeights);
		}
	}

	// keeps the four largest weights
	void AddInfluence(VertexInfluences& vertex, std::uint16_t index, float weight)
	{
		const size_t smallest = static_cast<size_t>(std::ranges::min_element(vertex.weights) - vertex.weights.begin());

		if (weight > vertex.weights[smallest])
		{
			vertex.indices[smallest] = index;
			vertex.weights[smallest] = weight;
		}
	}
}

ModelFile::ModelFile(const std::string& file)
{
	const std::string extension = GetExtension(file);

	THROW_INTERNAL_ERROR_IF("Binary glTF (.glb) is not supported", extension == ".glb");

	if (extension == ".fbx")
	{
		m_ownScene = FbxImporter::Read(file);
		m_pScene = m_ownScene.get();
	}
	else if (extension == ".obj" || extension == ".gltf")
	{
		m_importer = std::make_unique<Assimp::Importer>();
		m_pScene = AnimationImporter::ReadScene(*m_importer, file);

		THROW_INTERNAL_ERROR_IF(m_importer->GetErrorString(), m_pScene == nullptr);
	}
	else
	{
		const std::string message = "Invalid file extension was passed, extension: \"" + extension + "\".";

		THROW_INTERNAL_ERROR(message.c_str());
	}
}

ModelFile::~ModelFile() = default;

const aiScene& ModelFile::GetScene() const
{
	return *m_pScene;
}

std::string ModelFile::GetExtension(const std::string& path)
{
	std::string extension = std::filesystem::path(path).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	return extension;
}

const aiScene* AnimationImporter::ReadScene(Assimp::Importer& importer, const std::string& file)
{
	// these need a vertex for each face corner, assimp splits the vertices for them and loses weights while doing so
	constexpr unsigned int splittingSteps = aiProcess_GenNormals | aiProcess_CalcTangentSpace;

	const aiScene* scene = importer.ReadFile(file.c_str(),
		aiProcess_ConvertToLeftHanded |
		aiProcess_Triangulate |
		aiProcess_SortByPType |
		aiProcess_GenUVCoords |
		aiProcess_OptimizeMeshes |
		aiProcess_ValidateDataStructure |
		aiProcess_LimitBoneWeights);

	if (scene == nullptr)
		return nullptr;

	std::vector<MeshWeights> weights;

	for (unsigned int i = 0; i < scene->mNumMeshes; i++)
		weights.push_back(CollectWeights(*scene->mMeshes[i]));

	scene = importer.ApplyPostProcessing(splittingSteps);

	if (scene == nullptr)
		return nullptr;

	THROW_INTERNAL_ERROR_IF("Post processing changed the number of meshes", scene->mNumMeshes != weights.size());

	for (unsigned int i = 0; i < scene->mNumMeshes; i++)
		RestoreWeights(*scene->mMeshes[i], weights[i]);

	return scene;
}

std::shared_ptr<const AnimationSet> AnimationImporter::LoadAnimationSet(const std::string& path, float scale, const aiScene* scene)
{
	static std::map<std::pair<std::string, float>, std::weak_ptr<const AnimationSet>> cache;

	std::weak_ptr<const AnimationSet>& cached = cache[{ path, scale }];

	if (std::shared_ptr<const AnimationSet> set = cached.lock())
		return set;

	const std::string targetFile = ContentPaths::ResolveAsset(path);

	const std::string extension = ModelFile::GetExtension(path);

	THROW_INTERNAL_ERROR_IF("Binary glTF (.glb) is not supported", extension == ".glb");

	std::unique_ptr<ModelFile> file;

	if (scene == nullptr)
	{
		file = std::make_unique<ModelFile>(targetFile);
		scene = &file->GetScene();
	}

	std::shared_ptr<AnimationSet> set = std::make_shared<AnimationSet>(Import(*scene, scale));

	if (extension == ".gltf")
		GltfInterpolation::Apply(*set, targetFile);

	cached = set;

	return set;
}

AnimationSet AnimationImporter::Import(const aiScene& scene, float scale)
{
	THROW_INTERNAL_ERROR_IF("Scene has no nodes", scene.mRootNode == nullptr);

	AnimationSet set;
	set.scale = scale;

	// skeleton
	{
		std::vector<const aiNode*> nodes;
		std::vector<std::uint32_t> parents;
		CollectNodes(scene.mRootNode, Joint::none, nodes, parents);

		std::vector<Joint> joints(nodes.size());

		for (size_t i = 0; i < nodes.size(); i++)
		{
			aiVector3D nodeScale, position;
			aiQuaternion rotation;
			nodes[i]->mTransformation.Decompose(nodeScale, rotation, position);

			joints[i].name = nodes[i]->mName.C_Str();
			joints[i].parent = parents[i];
			joints[i].bindTransform.position = ToFloat3(position, scale);
			joints[i].bindTransform.rotation = ToFloat4(rotation);
			joints[i].bindTransform.scale = ToFloat3(nodeScale, 1.0f);
		}

		set.skeleton = Skeleton(std::move(joints));
	}

	for (unsigned int i = 0; i < scene.mNumAnimations; i++)
		set.clips.push_back(ImportClip(*scene.mAnimations[i], set.skeleton, scale));

	return set;
}

std::vector<const aiNode*> AnimationImporter::GetJointNodes(const aiScene& scene)
{
	std::vector<const aiNode*> nodes;
	std::vector<std::uint32_t> parents;

	if (scene.mRootNode != nullptr)
		CollectNodes(scene.mRootNode, Joint::none, nodes, parents);

	return nodes;
}

SkinData AnimationImporter::BuildSkin(std::span<const aiMesh* const> meshes, const Skeleton& skeleton, std::uint32_t nodeJoint, float scale)
{
	THROW_INTERNAL_ERROR_IF("Node of the skin is not a joint of the skeleton", nodeJoint >= skeleton.GetJointCount());

	SkinData skin;
	skin.meshes.reserve(meshes.size());

	for (const aiMesh* mesh : meshes)
	{
		std::vector<VertexInfluences>& vertices = skin.meshes.emplace_back(mesh->mNumVertices);

		for (unsigned int boneIndex = 0; boneIndex < mesh->mNumBones; boneIndex++)
		{
			const aiBone& bone = *mesh->mBones[boneIndex];
			const std::span<const aiVertexWeight> weights(bone.mWeights, bone.mNumWeights);

			// assimp lists joints which move nothing, with a weight of zero
			if (std::ranges::none_of(weights, [](const aiVertexWeight& weight) { return weight.mWeight > 0.0f; }))
				continue;

			const std::uint32_t joint = skeleton.FindJoint(bone.mName.C_Str());

			THROW_INTERNAL_ERROR_IF("Bone has no node with its name", joint == Joint::none);

			// column vectors to row vectors
			const aiMatrix4x4& m = bone.mOffsetMatrix;
			const DirectX::XMFLOAT4X4 inverseBind = {
				m.a1, m.b1, m.c1, m.d1,
				m.a2, m.b2, m.c2, m.d2,
				m.a3, m.b3, m.c3, m.d3,
				m.a4 * scale, m.b4 * scale, m.c4 * scale, m.d4 };

			const std::uint16_t paletteIndex = AddPaletteEntry(skin.palette, skin.jointBounds, joint, inverseBind);

			for (const aiVertexWeight& weight : weights)
			{
				THROW_INTERNAL_ERROR_IF("Bone weight of a vertex which does not exist", weight.mVertexId >= mesh->mNumVertices);

				AddInfluence(vertices[weight.mVertexId], paletteIndex, weight.mWeight);
			}
		}

		for (unsigned int vertexIndex = 0; vertexIndex < mesh->mNumVertices; vertexIndex++)
		{
			VertexInfluences& vertex = vertices[vertexIndex];
			float sum = vertex.weights[0] + vertex.weights[1] + vertex.weights[2] + vertex.weights[3];

			if (sum <= 0.0f)
			{
				vertex.indices = { { AddPaletteEntry(skin.palette, skin.jointBounds, nodeJoint, SkinPaletteEntry{}.inverseBind) } };
				vertex.weights = { { 1.0f } };
				sum = 1.0f;
			}

			const DirectX::XMFLOAT3 position = ToFloat3(mesh->mVertices[vertexIndex], scale);

			for (size_t i = 0; i < vertex.weights.size(); i++)
			{
				vertex.weights[i] /= sum;

				if (vertex.weights[i] <= 0.0f)
					continue;

				DirectX::XMFLOAT3 jointSpace;
				DirectX::XMStoreFloat3(&jointSpace, DirectX::XMVector3Transform(
					DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat4x4(&skin.palette[vertex.indices[i]].inverseBind)));

				skin.jointBounds[vertex.indices[i]].Add(BoundingBox(jointSpace, jointSpace));
			}
		}
	}

	return skin;
}
