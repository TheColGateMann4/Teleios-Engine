#include "AnimationImporter.h"
#include "GltfFile.h"
#include "GltfInterpolation.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"
#include "Scene/FbxImporter.h"
#include "System/ContentPaths.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>
#include <set>

using GltfJson::GetElement;
using GltfJson::GetMember;
using GltfJson::GetUnsigned;
using GltfJson::GetUnsignedOr;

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

	// nodes of the glTF scene in the order of GetJointNodes: depth first, parents first
	void CollectGltfNodes(const rapidjson::Value& nodes, size_t node, std::vector<size_t>& order)
	{
		// the file could contain a cycle
		THROW_INTERNAL_ERROR_IF("Invalid glTF file, the nodes are not a tree", order.size() >= nodes.Size());

		order.push_back(node);

		const rapidjson::Value& value = GetElement(nodes, node);

		if (value.HasMember("children"))
			for (size_t i = 0; i < value["children"].Size(); i++)
				CollectGltfNodes(nodes, GetUnsigned(GetElement(value["children"], i)), order);
	}

	// glTF matrices are column major for column vectors, which reads as row major for row vectors.
	// Mirrored like aiProcess_ConvertToLeftHanded does it
	DirectX::XMFLOAT4X4 ToInverseBind(const float* values, float scale)
	{
		DirectX::XMFLOAT4X4 result(values);

		for (int i = 0; i < 4; i++)
			if (i != 2)
			{
				result.m[2][i] = -result.m[2][i];
				result.m[i][2] = -result.m[i][2];
			}

		for (int i = 0; i < 3; i++)
			result.m[3][i] *= scale;

		return result;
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
	return ShareAnimationSet(path, scale, [&path, scale, scene]()
		{
			if (scene != nullptr)
				return ScaleAnimationSet(ReadAnimationSet(*scene, path), scale);

			const ModelFile file(ContentPaths::ResolveAsset(path));

			return ScaleAnimationSet(ReadAnimationSet(file.GetScene(), path), scale);
		});
}

std::shared_ptr<const AnimationSet> AnimationImporter::ShareAnimationSet(const std::string& path, float scale, const std::function<AnimationSet()>& create)
{
	static std::map<std::pair<std::string, float>, std::weak_ptr<const AnimationSet>> cache;

	std::weak_ptr<const AnimationSet>& cached = cache[{ path, scale }];

	if (std::shared_ptr<const AnimationSet> set = cached.lock())
		return set;

	std::shared_ptr<const AnimationSet> set = std::make_shared<const AnimationSet>(create());
	cached = set;

	return set;
}

AnimationSet AnimationImporter::ReadAnimationSet(const aiScene& scene, const std::string& path)
{
	AnimationSet set = Import(scene, 1.0f);

	if (ModelFile::GetExtension(path) == ".gltf")
		GltfInterpolation::Apply(set, ContentPaths::ResolveAsset(path));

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

std::unordered_map<std::uint32_t, NodeSkin> AnimationImporter::LoadSharedSkins(const std::string& path, const Skeleton& skeleton, float scale)
{
	std::unordered_map<std::uint32_t, NodeSkin> result;

	if (ModelFile::GetExtension(path) != ".gltf")
		return result;

	GltfFile file(ContentPaths::ResolveAsset(path));
	const rapidjson::Value& root = file.GetRoot();

	if (!root.HasMember("skins"))
		return result;

	const rapidjson::Value& nodes = GetMember(root, "nodes");

	THROW_INTERNAL_ERROR_IF("Invalid glTF file, nodes are not an array", !nodes.IsArray());

	// skins of each mesh
	std::map<size_t, std::set<size_t>> meshSkins;

	for (const rapidjson::Value& node : nodes.GetArray())
		if (node.HasMember("mesh") && node.HasMember("skin"))
			meshSkins[GetUnsigned(node["mesh"])].insert(GetUnsigned(node["skin"]));

	if (std::ranges::none_of(meshSkins, [](const auto& mesh) { return mesh.second.size() > 1; }))
		return result;

	// joint of each node of the file, found by walking the tree the way assimp built it. Nodes may have no or equal names
	std::vector<std::uint32_t> nodeJoints(nodes.Size(), Joint::none);
	{
		const rapidjson::Value& scene = GetElement(GetMember(root, "scenes"), GetUnsignedOr(root, "scene", 0));
		const rapidjson::Value& rootNodes = GetMember(scene, "nodes");

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, nodes of the scene are not an array", !rootNodes.IsArray());

		std::vector<size_t> order;

		for (const rapidjson::Value& node : rootNodes.GetArray())
			CollectGltfNodes(nodes, GetUnsigned(node), order);

		// assimp adds a root above several roots
		const size_t added = rootNodes.Size() == 1 ? 0 : 1;

		THROW_INTERNAL_ERROR_IF("Nodes of the glTF file differ from the imported ones", order.size() + added != skeleton.GetJointCount());

		for (size_t i = 0; i < order.size(); i++)
			nodeJoints.at(order[i]) = static_cast<std::uint32_t>(i + added);
	}

	const rapidjson::Value& skins = GetMember(root, "skins");

	for (size_t nodeIndex = 0; nodeIndex < nodes.Size(); nodeIndex++)
	{
		const rapidjson::Value& node = GetElement(nodes, nodeIndex);

		if (!node.HasMember("mesh") || !node.HasMember("skin") || nodeJoints[nodeIndex] == Joint::none ||
			meshSkins.at(GetUnsigned(node["mesh"])).size() < 2)
			continue;

		const rapidjson::Value& skin = GetElement(skins, GetUnsigned(node["skin"]));
		const rapidjson::Value& joints = GetMember(skin, "joints");

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, joints of a skin are not an array", !joints.IsArray());

		NodeSkin& nodeSkin = result[nodeJoints[nodeIndex]];

		for (const rapidjson::Value& joint : joints.GetArray())
		{
			const size_t jointNode = GetUnsigned(joint);

			THROW_INTERNAL_ERROR_IF("Joint of a skin is not a node of the scene",
				jointNode >= nodeJoints.size() || nodeJoints[jointNode] == Joint::none);

			nodeSkin.joints.push_back(nodeJoints[jointNode]);
		}

		if (skin.HasMember("inverseBindMatrices"))
		{
			const std::vector<float> values = file.ReadAccessor(GetUnsigned(skin["inverseBindMatrices"]), 16);

			THROW_INTERNAL_ERROR_IF("Skin needs one inverse bind matrix for each joint", values.size() < 16 * nodeSkin.joints.size());

			for (size_t i = 0; i < nodeSkin.joints.size(); i++)
				nodeSkin.inverseBinds.push_back(ToInverseBind(values.data() + 16 * i, scale));
		}
		else
			nodeSkin.inverseBinds.assign(nodeSkin.joints.size(), SkinPaletteEntry{}.inverseBind);
	}

	return result;
}

SkinData AnimationImporter::BuildSkin(std::span<const aiMesh* const> meshes, const Skeleton& skeleton, std::uint32_t nodeJoint, float scale,
	const NodeSkin* nodeSkin)
{
	THROW_INTERNAL_ERROR_IF("Node of the skin is not a joint of the skeleton", nodeJoint >= skeleton.GetJointCount());

	SkinData skin;
	skin.meshes.reserve(meshes.size());

	for (const aiMesh* mesh : meshes)
	{
		std::vector<VertexInfluences>& vertices = skin.meshes.emplace_back(mesh->mNumVertices);

		// bone k of the mesh is joint k of every skin which uses it
		THROW_INTERNAL_ERROR_IF("Bones of a mesh with several skins don't match the joints of the skin",
			nodeSkin != nullptr && mesh->mNumBones != 0 && mesh->mNumBones != nodeSkin->joints.size());

		for (unsigned int boneIndex = 0; boneIndex < mesh->mNumBones; boneIndex++)
		{
			const aiBone& bone = *mesh->mBones[boneIndex];
			const std::span<const aiVertexWeight> weights(bone.mWeights, bone.mNumWeights);

			// assimp lists joints which move nothing, with a weight of zero
			if (std::ranges::none_of(weights, [](const aiVertexWeight& weight) { return weight.mWeight > 0.0f; }))
				continue;

			std::uint32_t joint = Joint::none;
			DirectX::XMFLOAT4X4 inverseBind;

			if (nodeSkin != nullptr)
			{
				joint = nodeSkin->joints[boneIndex];
				inverseBind = nodeSkin->inverseBinds.at(boneIndex);

				THROW_INTERNAL_ERROR_IF("Skin uses a joint which does not exist", joint >= skeleton.GetJointCount());
			}
			else
			{
				joint = skeleton.FindJoint(bone.mName.C_Str());

				THROW_INTERNAL_ERROR_IF("Bone has no node with its name", joint == Joint::none);

				// column vectors to row vectors
				const aiMatrix4x4& m = bone.mOffsetMatrix;
				inverseBind = {
					m.a1, m.b1, m.c1, m.d1,
					m.a2, m.b2, m.c2, m.d2,
					m.a3, m.b3, m.c3, m.d3,
					m.a4 * scale, m.b4 * scale, m.c4 * scale, m.d4 };
			}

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
