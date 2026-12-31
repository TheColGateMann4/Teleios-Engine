// model files as plain data, and the import scale on top of it. None of it needs a GPU
#include "TestApplication.h"

#include "Animation/AnimationImporter.h"
#include "Animation/GltfInterpolation.h"
#include "Scene/ModelReader.h"
#include "System/ContentPaths.h"

#include <doctest/doctest.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>

#include <algorithm>
#include <set>

namespace
{
	using namespace DirectX;

	std::string GetModelPath(const std::string& name)
	{
		return "Assets/Models/glTF/" + name + "/glTF/" + name + ".gltf";
	}

	// what has to hold for every model
	void CheckModel(const ModelData& model)
	{
		REQUIRE_FALSE(model.meshes.empty());
		REQUIRE_FALSE(model.nodes.empty());

		for (const MeshData& mesh : model.meshes)
		{
			CAPTURE(mesh.name);

			const size_t count = mesh.positions.size();
			const auto isAbsentOrFull = [count](const auto& values) { return values.empty() || values.size() == count; };

			CHECK(count > 0);
			CHECK(isAbsentOrFull(mesh.normals));
			CHECK(isAbsentOrFull(mesh.tangents));
			CHECK(mesh.bitangents.size() == mesh.tangents.size());
			CHECK(isAbsentOrFull(mesh.textureCoords));
			CHECK(isAbsentOrFull(mesh.colors));
			CHECK(mesh.material < model.materials.size());
			CHECK(mesh.indices.size() % 3 == 0);
			CHECK(std::ranges::all_of(mesh.indices, [count](std::uint32_t index) { return index < count; }));
		}

		std::set<std::string> materialNames;

		for (const ModelMaterialData& material : model.materials)
			CHECK(materialNames.insert(material.name).second);

		CHECK(model.nodes.front().parent == ModelNodeData::noParent);

		for (std::uint32_t i = 0; i < model.nodes.size(); i++)
		{
			if (i > 0)
				CHECK(model.nodes[i].parent < i);

			for (const std::uint32_t mesh : model.nodes[i].meshes)
				CHECK(mesh < model.meshes.size());
		}
	}

	bool IsSame(const std::vector<XMFLOAT3>& a, const std::vector<XMFLOAT3>& b)
	{
		return std::ranges::equal(a, b, [](const XMFLOAT3& x, const XMFLOAT3& y) { return x.x == y.x && x.y == y.y && x.z == y.z; });
	}

	bool IsSame(const std::vector<XMFLOAT4>& a, const std::vector<XMFLOAT4>& b)
	{
		return std::ranges::equal(a, b, [](const XMFLOAT4& x, const XMFLOAT4& y) { return x.x == y.x && x.y == y.y && x.z == y.z && x.w == y.w; });
	}

	// the set as it is imported at that scale
	AnimationSet ImportAtScale(const aiScene& scene, const std::string& path, float scale)
	{
		AnimationSet set = AnimationImporter::Import(scene, scale);
		GltfInterpolation::Apply(set, ContentPaths::ResolveAsset(path));

		return set;
	}

	void CheckSameSet(const AnimationSet& actual, const AnimationSet& expected)
	{
		CHECK(actual.scale == expected.scale);
		REQUIRE(actual.skeleton.GetJointCount() == expected.skeleton.GetJointCount());

		for (size_t i = 0; i < actual.skeleton.GetJointCount(); i++)
		{
			const Joint& a = actual.skeleton.GetJoints()[i];
			const Joint& b = expected.skeleton.GetJoints()[i];

			CHECK(a.name == b.name);
			CHECK(a.parent == b.parent);
			CHECK(IsSame({ a.bindTransform.position, a.bindTransform.scale }, { b.bindTransform.position, b.bindTransform.scale }));
			CHECK(IsSame({ a.bindTransform.rotation }, { b.bindTransform.rotation }));
		}

		REQUIRE(actual.clips.size() == expected.clips.size());

		for (size_t clip = 0; clip < actual.clips.size(); clip++)
		{
			CHECK(actual.clips[clip].duration == expected.clips[clip].duration);
			REQUIRE(actual.clips[clip].tracks.size() == expected.clips[clip].tracks.size());

			for (size_t track = 0; track < actual.clips[clip].tracks.size(); track++)
			{
				const JointTrack& a = actual.clips[clip].tracks[track];
				const JointTrack& b = expected.clips[clip].tracks[track];

				CHECK(a.joint == b.joint);
				CHECK(a.positions.times == b.positions.times);
				CHECK(IsSame(a.positions.values, b.positions.values));
				CHECK(IsSame(a.positions.inTangents, b.positions.inTangents));
				CHECK(IsSame(a.positions.outTangents, b.positions.outTangents));
				CHECK(IsSame(a.rotations.values, b.rotations.values));
				CHECK(IsSame(a.scales.values, b.scales.values));
			}
		}
	}

	bool IsNear(const XMFLOAT3& a, const XMFLOAT3& b, float scale)
	{
		const float tolerance = 1e-4f * std::max(scale, 1.0f);

		return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance && std::abs(a.z - b.z) <= tolerance;
	}
}

TEST_SUITE("ModelData")
{
	TEST_CASE("A static glTF file is read")
	{
		const ModelData model = ModelReader::Read(GetModelPath("DamagedHelmet"));

		CheckModel(model);
		CHECK(model.animations == nullptr);
		CHECK(model.skins.empty());
		REQUIRE(model.meshes.size() == 1);
		CHECK(model.meshes[0].positions.size() == model.meshes[0].normals.size());
		CHECK(model.meshes[0].tangents.size() == model.meshes[0].positions.size());
		CHECK(model.meshes[0].textureCoords.size() == model.meshes[0].positions.size());
		CHECK(model.materials[model.meshes[0].material].properties.hasAlbedoMap);
	}

	TEST_CASE("Unnamed materials of a file are told apart")
	{
		const ModelData model = ModelReader::Read(GetModelPath("Sponza"));

		CheckModel(model);
		REQUIRE(model.materials.size() >= 25);

		std::set<std::string> albedoMaps;

		for (const ModelMaterialData& material : model.materials)
			albedoMaps.insert(material.properties.albedoMapPath);

		CHECK(albedoMaps.size() > 20);
	}

	TEST_CASE("Animated and skinned glTF files are read")
	{
		for (const char* name : { "Fox", "CesiumMan", "BrainStem" })
		{
			CAPTURE(name);

			const ModelData model = ModelReader::Read(GetModelPath(name));

			CheckModel(model);
			REQUIRE(model.animations != nullptr);
			CHECK_FALSE(model.animations->clips.empty());
			CHECK(model.animations->scale == 1.0f);
			CHECK(model.animations->skeleton.GetJointCount() == model.nodes.size());
			REQUIRE_FALSE(model.skins.empty());

			for (const auto& [node, skin] : model.skins)
			{
				REQUIRE(node < model.nodes.size());
				REQUIRE(skin.meshes.size() == model.nodes[node].meshes.size());
				CHECK(skin.jointBounds.size() == skin.palette.size());

				for (const SkinPaletteEntry& entry : skin.palette)
					CHECK(entry.joint < model.animations->skeleton.GetJointCount());

				for (size_t i = 0; i < skin.meshes.size(); i++)
				{
					REQUIRE(skin.meshes[i].size() == model.meshes[model.nodes[node].meshes[i]].positions.size());

					for (const VertexInfluences& vertex : skin.meshes[i])
					{
						CHECK(vertex.weights[0] + vertex.weights[1] + vertex.weights[2] + vertex.weights[3] == doctest::Approx(1.0f));

						for (const std::uint16_t index : vertex.indices)
							CHECK(index < skin.palette.size());
					}
				}
			}
		}
	}

	TEST_CASE("Scaled animations and skins equal the ones imported at that scale")
	{
		for (const char* name : { "Fox", "BrainStem", "InterpolationTest", "RecursiveSkeletons" })
		{
			const std::string path = GetModelPath(name);
			const ModelData model = ModelReader::Read(path);
			REQUIRE(model.animations != nullptr);

			Assimp::Importer importer;
			const aiScene* scene = AnimationImporter::ReadScene(importer, ContentPaths::ResolveAsset(path));
			REQUIRE(scene != nullptr);

			const std::vector<const aiNode*> nodes = AnimationImporter::GetJointNodes(*scene);

			for (const float scale : { 0.055f, 3.0f })
			{
				CAPTURE(name);
				CAPTURE(scale);

				const AnimationSet expected = ImportAtScale(*scene, path, scale);
				CheckSameSet(ScaleAnimationSet(*model.animations, scale), expected);

				const auto sharedSkins = AnimationImporter::LoadSharedSkins(path, expected.skeleton, scale);

				for (const auto& [node, skin] : model.skins)
				{
					std::vector<const aiMesh*> meshes;

					for (const std::uint32_t mesh : model.nodes[node].meshes)
						meshes.push_back(scene->mMeshes[mesh]);

					const auto shared = sharedSkins.find(node);
					const SkinData imported = AnimationImporter::BuildSkin(meshes, expected.skeleton, node, scale,
						shared == sharedSkins.end() ? nullptr : &shared->second);
					const SkinData scaled = ScaleSkin(skin, scale);

					REQUIRE(scaled.palette.size() == imported.palette.size());

					for (size_t i = 0; i < scaled.palette.size(); i++)
					{
						CHECK(scaled.palette[i].joint == imported.palette[i].joint);
						CHECK(memcmp(&scaled.palette[i].inverseBind, &imported.palette[i].inverseBind, sizeof(XMFLOAT4X4)) == 0);

						// the bounds are calculated from the positions, so they are only near
						CHECK(IsNear(scaled.jointBounds[i].min, imported.jointBounds[i].min, scale));
						CHECK(IsNear(scaled.jointBounds[i].max, imported.jointBounds[i].max, scale));
					}

					for (size_t mesh = 0; mesh < scaled.meshes.size(); mesh++)
						for (size_t i = 0; i < scaled.meshes[mesh].size(); i++)
						{
							CHECK(scaled.meshes[mesh][i].indices == imported.meshes[mesh][i].indices);
							CHECK(scaled.meshes[mesh][i].weights == imported.meshes[mesh][i].weights);
						}
				}
			}
		}
	}

	TEST_CASE("One set is shared by all models of a file and scale")
	{
		const std::string path = GetModelPath("Fox");
		const ModelData model = ModelReader::Read(path);

		const auto scaled = [&model]() { return ScaleAnimationSet(*model.animations, 0.25f); };
		const std::shared_ptr<const AnimationSet> first = AnimationImporter::ShareAnimationSet(path, 0.25f, scaled);

		CHECK(AnimationImporter::ShareAnimationSet(path, 0.25f, scaled) == first);
		CHECK(AnimationImporter::LoadAnimationSet(path, 0.25f) == first);
	}
}
