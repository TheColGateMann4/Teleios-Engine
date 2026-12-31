#include "ModelContent.h"
#include "Assets/AssetLibrary.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/ObjectReader.h"

#include <cstring>
#include <format>

namespace
{
	// the structure as it is saved. Types which other code may describe too are copied or derived from
	struct SavedMaterial : MaterialProperties::MaterialProperties
	{
		std::string name;
		std::uint8_t workflow = 0; // takes the place of materialWorkflow
	};

	struct SavedMesh
	{
		std::string name;
		std::uint32_t material = 0;
	};

	struct SavedNode : ModelNodeData {};
	struct SavedPointLight : ModelPointLightData {};
	struct SavedCamera : ModelCameraData {};

	struct SavedJoint
	{
		std::string name;
		std::uint32_t parent = 0;
		DirectX::XMFLOAT3 position = {};
		DirectX::XMFLOAT4 rotation = {};
		DirectX::XMFLOAT3 scale = {};
	};

	struct SavedTrack
	{
		std::uint32_t joint = 0;
		std::uint8_t positions = 0; // interpolations
		std::uint8_t rotations = 0;
		std::uint8_t scales = 0;
	};

	struct SavedClip
	{
		std::string name;
		float duration = 0.0f;
		std::vector<SavedTrack> tracks;
	};

	struct SavedModel
	{
		std::vector<SavedMaterial> materials;
		std::vector<SavedMesh> meshes;
		std::vector<SavedNode> nodes;
		std::vector<SavedPointLight> pointLights;
		std::vector<SavedCamera> cameras;

		bool isAnimated = false;
		float animationScale = 1.0f;
		std::vector<SavedJoint> joints;
		std::vector<SavedClip> clips;

		std::vector<std::uint32_t> skinnedNodes;
	};

	void Describe(TypeBuilder<SavedMaterial>& type)
	{
		using Properties = MaterialProperties::MaterialProperties;

		type.SetName("ModelMaterial");
		type.Field("name", &SavedMaterial::name);
		type.Field("workflow", &SavedMaterial::workflow);

		type.Field("hasAnyMap", &Properties::hasAnyMap);
		type.Field("hasAlbedoMap", &Properties::hasAlbedoMap);
		type.Field("hasNormalMap", &Properties::hasNormalMap);
		type.Field("hasSpecularMap", &Properties::hasSpecularMap);
		type.Field("hasGlosinessMap", &Properties::hasGlosinessMap);
		type.Field("hasMetalnessMap", &Properties::hasMetalnessMap);
		type.Field("hasRoughnessMap", &Properties::hasRoughnessMap);
		type.Field("hasAmbientMap", &Properties::hasAmbientMap);

		type.Field("albedoMapPath", &Properties::albedoMapPath);
		type.Field("normalMapPath", &Properties::normalMapPath);
		type.Field("specularMetalnessMapPath", &Properties::specularMetalnessMapPath);
		type.Field("glosinessRoughnessMapPath", &Properties::glosinessRoughnessMapPath);
		type.Field("ambientMapPath", &Properties::ambientMapPath);

		type.Field("albedo", &Properties::albedo);
		type.Field("ambient", &Properties::ambient);
		type.Field("specularColor", &Properties::specularColor);
		type.Field("reflective", &Properties::reflective);

		type.Field("specularOneChannelOnly", &Properties::specularOneChannelOnly);
		type.Field("ignoreDiffseAlpha", &Properties::ignoreDiffseAlpha);
		type.Field("twoSided", &Properties::twoSided);
		type.Field("isTransparent", &Properties::isTransparent);
		type.Field("roughnessMetalnessInOneTexture", &Properties::roughnessMetalnessInOneTexture);
		type.Field("isUnlit", &Properties::isUnlit);
		type.Field("isTextureMirrored", &Properties::isTextureMirrored);

		type.Field("specular", &Properties::specular);
		type.Field("glosiness", &Properties::glosiness);
		type.Field("metalness", &Properties::metalness);
		type.Field("roughness", &Properties::roughness);
		type.Field("opacity", &Properties::opacity);
	}

	void Describe(TypeBuilder<SavedMesh>& type)
	{
		type.SetName("ModelMesh");
		type.Field("name", &SavedMesh::name);
		type.Field("material", &SavedMesh::material);
	}

	void Describe(TypeBuilder<SavedNode>& type)
	{
		type.SetName("ModelNode");
		type.Field("name", &ModelNodeData::name);
		type.Field("parent", &ModelNodeData::parent);
		type.Field("transform", &ModelNodeData::transform);
		type.Field("meshes", &ModelNodeData::meshes);
	}

	void Describe(TypeBuilder<SavedPointLight>& type)
	{
		type.SetName("ModelPointLight");
		type.Field("position", &ModelPointLightData::position);
		type.Field("color", &ModelPointLightData::color);
	}

	void Describe(TypeBuilder<SavedCamera>& type)
	{
		type.SetName("ModelCamera");
		type.Field("position", &ModelCameraData::position);
		type.Field("rotation", &ModelCameraData::rotation);
		type.Field("fovAngleY", &ModelCameraData::fovAngleY);
		type.Field("aspectRatio", &ModelCameraData::aspectRatio);
		type.Field("nearZ", &ModelCameraData::nearZ);
		type.Field("farZ", &ModelCameraData::farZ);
	}

	void Describe(TypeBuilder<SavedJoint>& type)
	{
		type.SetName("ModelJoint");
		type.Field("name", &SavedJoint::name);
		type.Field("parent", &SavedJoint::parent);
		type.Field("position", &SavedJoint::position);
		type.Field("rotation", &SavedJoint::rotation);
		type.Field("scale", &SavedJoint::scale);
	}

	void Describe(TypeBuilder<SavedTrack>& type)
	{
		type.SetName("ModelTrack");
		type.Field("joint", &SavedTrack::joint);
		type.Field("positions", &SavedTrack::positions);
		type.Field("rotations", &SavedTrack::rotations);
		type.Field("scales", &SavedTrack::scales);
	}

	void Describe(TypeBuilder<SavedClip>& type)
	{
		type.SetName("ModelClip");
		type.Field("name", &SavedClip::name);
		type.Field("duration", &SavedClip::duration);
		type.Field("tracks", &SavedClip::tracks);
	}

	void Describe(TypeBuilder<SavedModel>& type)
	{
		type.SetName("Model");
		type.Field("materials", &SavedModel::materials);
		type.Field("meshes", &SavedModel::meshes);
		type.Field("nodes", &SavedModel::nodes);
		type.Field("pointLights", &SavedModel::pointLights);
		type.Field("cameras", &SavedModel::cameras);
		type.Field("isAnimated", &SavedModel::isAnimated);
		type.Field("animationScale", &SavedModel::animationScale);
		type.Field("joints", &SavedModel::joints);
		type.Field("clips", &SavedModel::clips);
		type.Field("skinnedNodes", &SavedModel::skinnedNodes);
	}

	[[noreturn]] void Fail(const std::string& reason)
	{
		THROW_INTERNAL_ERROR(("Model content: " + reason).c_str());
	}

	void Check(bool isRight, const char* reason)
	{
		if (!isRight)
			Fail(reason);
	}

	template<class T>
	void WriteBlock(PacketWriter& writer, const std::vector<T>& values)
	{
		static_assert(std::is_trivially_copyable_v<T>);

		Check(values.size() <= std::numeric_limits<std::uint32_t>::max(), "too many elements");

		writer.Write(static_cast<std::uint32_t>(values.size()));
		writer.WriteBytes(std::as_bytes(std::span(values)));
	}

	template<class T>
	void ReadBlock(PacketReader& reader, std::vector<T>& values)
	{
		static_assert(std::is_trivially_copyable_v<T>);

		// checked against what is left before the memory is allocated
		const std::uint32_t count = reader.ReadCount(sizeof(T));
		const std::span<const std::byte> bytes = reader.ReadBytes(count * sizeof(T));

		Check(reader.IsValid(), "a block is cut off");

		values.resize(count);

		if (count != 0)
			std::memcpy(values.data(), bytes.data(), bytes.size());
	}

	template<class T>
	void WriteKeys(PacketWriter& writer, const AnimationKeys<T>& keys)
	{
		WriteBlock(writer, keys.times);
		WriteBlock(writer, keys.values);
		WriteBlock(writer, keys.inTangents);
		WriteBlock(writer, keys.outTangents);
	}

	template<class T>
	void ReadKeys(PacketReader& reader, std::uint8_t interpolation, AnimationKeys<T>& keys)
	{
		Check(interpolation <= static_cast<std::uint8_t>(AnimationInterpolation::Cubic), "unknown interpolation");
		keys.interpolation = static_cast<AnimationInterpolation>(interpolation);

		ReadBlock(reader, keys.times);
		ReadBlock(reader, keys.values);
		ReadBlock(reader, keys.inTangents);
		ReadBlock(reader, keys.outTangents);
	}

	template<class T>
	void CheckKeys(const AnimationKeys<T>& keys)
	{
		const size_t tangentCount = keys.interpolation == AnimationInterpolation::Cubic ? keys.times.size() : 0;

		Check(keys.values.size() == keys.times.size(), "keys and times differ in number");
		Check(keys.inTangents.size() == tangentCount && keys.outTangents.size() == tangentCount, "wrong number of tangents");
	}

	// everything which later code relies on to stay inside of its arrays
	void Validate(const ModelData& model)
	{
		// the first node is the root of the model
		Check(!model.nodes.empty(), "a model without nodes");

		for (const MeshData& mesh : model.meshes)
		{
			const size_t count = mesh.positions.size();
			const auto isAbsentOrFull = [count](const auto& values) { return values.empty() || values.size() == count; };

			Check(isAbsentOrFull(mesh.normals) && isAbsentOrFull(mesh.tangents) && isAbsentOrFull(mesh.bitangents)
				&& isAbsentOrFull(mesh.textureCoords) && isAbsentOrFull(mesh.colors), "vertex data differ in number");
			Check(mesh.tangents.size() == mesh.bitangents.size(), "tangents without bitangents");
			Check(mesh.material < model.materials.size(), "material of a mesh is out of range");
			Check(mesh.indices.size() % 3 == 0, "indices are no triangles");

			for (const std::uint32_t index : mesh.indices)
				Check(index < count, "index of a vertex is out of range");
		}

		for (size_t i = 0; i < model.nodes.size(); i++)
		{
			const ModelNodeData& node = model.nodes[i];

			Check(node.parent == ModelNodeData::noParent || node.parent < i, "parent of a node does not come before it");

			for (const std::uint32_t mesh : node.meshes)
				Check(mesh < model.meshes.size() && !model.meshes[mesh].indices.empty(), "mesh of a node is out of range or has no triangles");
		}

		if (!model.animations)
		{
			Check(model.skins.empty(), "skins without a skeleton");
			return;
		}

		const std::uint32_t jointCount = model.animations->skeleton.GetJointCount();

		Check(jointCount == model.nodes.size(), "joints and nodes differ in number");

		for (const AnimationClip& clip : model.animations->clips)
			for (const JointTrack& track : clip.tracks)
			{
				Check(track.joint < jointCount, "joint of a track is out of range");

				CheckKeys(track.positions);
				CheckKeys(track.rotations);
				CheckKeys(track.scales);
			}

		for (const auto& [node, skin] : model.skins)
		{
			Check(node < model.nodes.size(), "node of a skin is out of range");
			Check(skin.jointBounds.size() == skin.palette.size(), "palette and bounds of a skin differ in number");
			Check(skin.meshes.size() == model.nodes[node].meshes.size(), "skin and node differ in the number of meshes");

			for (const SkinPaletteEntry& entry : skin.palette)
				Check(entry.joint < jointCount, "joint of a skin is out of range");

			for (size_t i = 0; i < skin.meshes.size(); i++)
			{
				Check(skin.meshes[i].size() == model.meshes[model.nodes[node].meshes[i]].positions.size(), "influences and vertices differ in number");

				for (const VertexInfluences& vertex : skin.meshes[i])
					for (const std::uint16_t index : vertex.indices)
						Check(index < skin.palette.size(), "influence is out of the palette");
			}
		}
	}
}

std::vector<std::byte> ModelContent::Write(const ModelData& model)
{
	Validate(model);

	SavedModel saved;

	for (const ModelMaterialData& material : model.materials)
	{
		Check(material.properties.renderTexture == nullptr, "a render texture only exists while running, it can't be saved");

		SavedMaterial& result = saved.materials.emplace_back();
		static_cast<MaterialProperties::MaterialProperties&>(result) = material.properties;
		result.name = material.name;
		result.workflow = static_cast<std::uint8_t>(material.properties.materialWorkflow);
	}

	for (const MeshData& mesh : model.meshes)
		saved.meshes.push_back({ mesh.name, mesh.material });

	for (const ModelNodeData& node : model.nodes)
		saved.nodes.push_back({ node });

	for (const ModelPointLightData& light : model.pointLights)
		saved.pointLights.push_back({ light });

	for (const ModelCameraData& camera : model.cameras)
		saved.cameras.push_back({ camera });

	if (model.animations)
	{
		saved.isAnimated = true;
		saved.animationScale = model.animations->scale;

		for (const Joint& joint : model.animations->skeleton.GetJoints())
			saved.joints.push_back({ joint.name, joint.parent, joint.bindTransform.position, joint.bindTransform.rotation, joint.bindTransform.scale });

		for (const AnimationClip& clip : model.animations->clips)
		{
			SavedClip& result = saved.clips.emplace_back();
			result.name = clip.name;
			result.duration = clip.duration;

			for (const JointTrack& track : clip.tracks)
				result.tracks.push_back({ track.joint, static_cast<std::uint8_t>(track.positions.interpolation),
					static_cast<std::uint8_t>(track.rotations.interpolation), static_cast<std::uint8_t>(track.scales.interpolation) });
		}
	}

	for (const auto& [node, skin] : model.skins)
		saved.skinnedNodes.push_back(node);

	ObjectWriter writer;
	writer.Write(saved);

	// the blocks follow in the order of the structure
	PacketWriter& values = writer.GetValues();

	for (const MeshData& mesh : model.meshes)
	{
		WriteBlock(values, mesh.positions);
		WriteBlock(values, mesh.normals);
		WriteBlock(values, mesh.tangents);
		WriteBlock(values, mesh.bitangents);
		WriteBlock(values, mesh.textureCoords);
		WriteBlock(values, mesh.colors);
		WriteBlock(values, mesh.indices);
	}

	if (model.animations)
		for (const AnimationClip& clip : model.animations->clips)
			for (const JointTrack& track : clip.tracks)
			{
				WriteKeys(values, track.positions);
				WriteKeys(values, track.rotations);
				WriteKeys(values, track.scales);
			}

	for (const auto& [node, skin] : model.skins)
	{
		WriteBlock(values, skin.palette);

		// boxes can't be copied as bytes
		std::vector<DirectX::XMFLOAT3> bounds;

		for (const BoundingBox& box : skin.jointBounds)
		{
			bounds.push_back(box.min);
			bounds.push_back(box.max);
		}

		WriteBlock(values, bounds);

		values.Write(static_cast<std::uint32_t>(skin.meshes.size()));

		for (const std::vector<VertexInfluences>& influences : skin.meshes)
			WriteBlock(values, influences);
	}

	return writer.Finish();
}

ModelData ModelContent::Read(std::span<const std::byte> content)
{
	ObjectReader reader(content);
	SavedModel saved;

	Check(reader.Read(saved), "the structure is damaged");

	if (!reader.GetIssues().empty())
		Fail(reader.GetIssues().front());

	PacketReader& values = reader.GetValues();
	ModelData model;

	for (SavedMaterial& material : saved.materials)
	{
		Check(material.workflow <= static_cast<std::uint8_t>(MaterialProperties::MaterialWorkflow::specularGlossiness), "unknown workflow of a material");

		ModelMaterialData& result = model.materials.emplace_back();
		result.name = std::move(material.name);
		result.properties = static_cast<const MaterialProperties::MaterialProperties&>(material);
		result.properties.materialWorkflow = static_cast<MaterialProperties::MaterialWorkflow>(material.workflow);
	}

	for (SavedMesh& mesh : saved.meshes)
	{
		MeshData& result = model.meshes.emplace_back();
		result.name = std::move(mesh.name);
		result.material = mesh.material;

		ReadBlock(values, result.positions);
		ReadBlock(values, result.normals);
		ReadBlock(values, result.tangents);
		ReadBlock(values, result.bitangents);
		ReadBlock(values, result.textureCoords);
		ReadBlock(values, result.colors);
		ReadBlock(values, result.indices);
	}

	model.nodes.assign(saved.nodes.begin(), saved.nodes.end());
	model.pointLights.assign(saved.pointLights.begin(), saved.pointLights.end());
	model.cameras.assign(saved.cameras.begin(), saved.cameras.end());

	if (saved.isAnimated)
	{
		std::vector<Joint> joints;

		for (std::uint32_t i = 0; i < saved.joints.size(); i++)
		{
			SavedJoint& joint = saved.joints[i];

			Check(joint.parent == Joint::none || joint.parent < i, "parent of a joint does not come before it");

			joints.push_back({ std::move(joint.name), joint.parent, { joint.position, joint.rotation, joint.scale } });
		}

		auto animations = std::make_shared<AnimationSet>();
		animations->skeleton = Skeleton(std::move(joints));
		animations->scale = saved.animationScale;

		for (SavedClip& clip : saved.clips)
		{
			AnimationClip& result = animations->clips.emplace_back();
			result.name = std::move(clip.name);
			result.duration = clip.duration;

			for (const SavedTrack& track : clip.tracks)
			{
				JointTrack& resultTrack = result.tracks.emplace_back();
				resultTrack.joint = track.joint;

				ReadKeys(values, track.positions, resultTrack.positions);
				ReadKeys(values, track.rotations, resultTrack.rotations);
				ReadKeys(values, track.scales, resultTrack.scales);
			}
		}

		model.animations = std::move(animations);
	}

	for (const std::uint32_t node : saved.skinnedNodes)
	{
		SkinData skin;
		ReadBlock(values, skin.palette);

		std::vector<DirectX::XMFLOAT3> bounds;
		ReadBlock(values, bounds);

		Check(bounds.size() % 2 == 0, "a bounding box is cut off");

		for (size_t i = 0; i < bounds.size(); i += 2)
			skin.jointBounds.emplace_back(bounds[i], bounds[i + 1]);

		// each block has at least its count
		const std::uint32_t meshCount = values.ReadCount(sizeof(std::uint32_t));
		skin.meshes.resize(meshCount);

		for (std::vector<VertexInfluences>& influences : skin.meshes)
			ReadBlock(values, influences);

		Check(model.skins.emplace(node, std::move(skin)).second, "a node has two skins");
	}

	Check(values.IsValid() && values.IsAtEnd(), "the size of the content is wrong");

	Validate(model);

	return model;
}

ModelData ModelContent::Load(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return Read(library.Load(library.Require(path, AssetType::Model), AssetType::Model, version));
}
