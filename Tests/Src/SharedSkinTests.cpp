// meshes which are used by nodes with different skins
#include "TestApplication.h"

#include "Animation/AnimationPose.h"
#include "Animation/AnimationSets.h"
#include "Importer/AnimationImporter.h"

#include <doctest/doctest.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>

#include <algorithm>
#include <set>

namespace
{
	using namespace DirectX;

	struct ImportedModel
	{
		Assimp::Importer importer;
		const aiScene* scene = nullptr;
		std::shared_ptr<const AnimationSet> set;
		std::vector<const aiNode*> nodes;
		std::unordered_map<std::uint32_t, NodeSkin> sharedSkins;
		std::vector<XMMATRIX> bindPose;

		ImportedModel(const ImportedModel&) = delete;
		ImportedModel& operator=(const ImportedModel&) = delete;
		ImportedModel(ImportedModel&&) = delete;
		ImportedModel& operator=(ImportedModel&&) = delete;

		ImportedModel(const std::string& name, float scale)
		{
			const std::string file = "Models/glTF/" + name + "/glTF/" + name + ".gltf";

			scene = AnimationImporter::ReadScene(importer, AudioTestTools::GetAssetPath(file));
			REQUIRE_MESSAGE(scene != nullptr, importer.GetErrorString());

			set = AnimationSets::Load("Assets/" + file, scale);
			nodes = AnimationImporter::GetJointNodes(*scene);
			sharedSkins = AnimationImporter::LoadSharedSkins("Assets/" + file, set->skeleton, scale);

			AnimationPose pose;
			pose.SetBindPose(set->skeleton);
			pose.CalculateModelMatrices(set->skeleton, bindPose);
		}

		std::vector<const aiMesh*> GetMeshes(std::uint32_t joint) const
		{
			std::vector<const aiMesh*> meshes;

			for (unsigned int i = 0; i < nodes[joint]->mNumMeshes; i++)
				meshes.push_back(scene->mMeshes[nodes[joint]->mMeshes[i]]);

			return meshes;
		}
	};

	// number of a node which assimp named "nodes[number]" since it has no name
	int GetNodeNumber(const std::string& name)
	{
		REQUIRE(name.starts_with("nodes["));

		return std::stoi(name.substr(6));
	}

	float GetLargestDifference(const std::vector<const aiMesh*>& meshes, const SkinData& skin, const std::vector<XMMATRIX>& joints, FXMMATRIX bind, float scale)
	{
		float difference = 0.0f;

		for (size_t meshIndex = 0; meshIndex < meshes.size(); meshIndex++)
			for (unsigned int i = 0; i < meshes[meshIndex]->mNumVertices; i++)
			{
				const aiVector3D& source = meshes[meshIndex]->mVertices[i];
				const XMVECTOR position = XMVectorSet(source.x * scale, source.y * scale, source.z * scale, 1.0f);
				const VertexInfluences& vertex = skin.meshes[meshIndex][i];

				XMVECTOR skinned = XMVectorZero();

				for (size_t k = 0; k < vertex.weights.size(); k++)
				{
					if (vertex.weights[k] <= 0.0f)
						continue;

					const SkinPaletteEntry& entry = skin.palette.at(vertex.indices[k]);
					const XMMATRIX matrix = XMLoadFloat4x4(&entry.inverseBind) * joints.at(entry.joint);

					skinned = XMVectorAdd(skinned, XMVectorScale(XMVector3Transform(position, matrix), vertex.weights[k]));
				}

				const XMVECTOR error = XMVector3Length(XMVectorSubtract(skinned, XMVector3Transform(position, bind)));
				difference = std::max(difference, XMVectorGetX(error));
			}

		return difference;
	}
}

TEST_SUITE("Animation")
{
	TEST_CASE("Every node of a shared mesh is posed by its own skin")
	{
		constexpr float scale = 0.5f;

		const ImportedModel model("RecursiveSkeletons", scale);
		REQUIRE(model.sharedSkins.size() == 84);

		std::set<std::uint32_t> usedJoints;
		std::set<std::array<int, 4>> bindMatrices;
		int checked = 0;

		for (std::uint32_t joint = 0; joint < model.nodes.size(); joint++)
		{
			if (model.nodes[joint]->mNumMeshes == 0)
				continue;

			const int node = GetNodeNumber(model.nodes[joint]->mName.C_Str());
			CAPTURE(node);

			const std::vector<const aiMesh*> meshes = model.GetMeshes(joint);
			const SkinData skin = AnimationImporter::BuildSkin(meshes, model.set->skeleton, joint, scale, &model.sharedSkins.at(joint));

			// the skin of each node of this model is made of the ten nodes before it
			for (const SkinPaletteEntry& entry : skin.palette)
			{
				const int jointNode = GetNodeNumber(model.set->skeleton.GetJoints()[entry.joint].name);

				CHECK(jointNode >= node - 10);
				CHECK(jointNode < node);
				CHECK(usedJoints.insert(entry.joint).second);
			}

			// all joints of a skin place the mesh the same way in the bind pose
			const XMMATRIX bind = XMLoadFloat4x4(&skin.palette.at(0).inverseBind) * model.bindPose[skin.palette[0].joint];

			CHECK(GetLargestDifference(meshes, skin, model.bindPose, bind, scale) < 1e-3f);

			XMFLOAT4X4 values;
			XMStoreFloat4x4(&values, bind);

			const std::array<int, 4> key = { { static_cast<int>(std::lround(values._11 * 1000.0f)), static_cast<int>(std::lround(values._41 * 100.0f)),
				static_cast<int>(std::lround(values._42 * 100.0f)), static_cast<int>(std::lround(values._43 * 100.0f)) } };

			CHECK(bindMatrices.insert(key).second);

			// the first and the last skin as the file has them, mirrored and scaled
			if (node == 10)
				CHECK(key == std::array<int, 4>{ { 1000, 1250, 0, -1250 } });
			else if (node == 923)
				CHECK(key == std::array<int, 4>{ { 90, 1445, 5850, 1445 } });

			checked++;
		}

		CHECK(checked == 84);
	}

	TEST_CASE("Models without shared skins keep their palettes")
	{
		for (const char* name : { "Fox", "SimpleSkin", "RiggedSimple", "RiggedFigure", "BrainStem", "CesiumMan" })
		{
			CAPTURE(name);

			const ImportedModel model(name, 1.0f);

			// so the importer passes no node skin, which is the only thing that could change a palette
			CHECK(model.sharedSkins.empty());
		}
	}

	TEST_CASE("Skins of the file give the same palettes as the bones of assimp")
	{
		// checks the conversion of the matrices of the file against the one of assimp
		const ImportedModel recursive("RecursiveSkeletons", 2.0f);

		std::uint32_t last = 0;

		for (std::uint32_t joint = 0; joint < recursive.nodes.size(); joint++)
			if (recursive.nodes[joint]->mNumMeshes != 0 && GetNodeNumber(recursive.nodes[joint]->mName.C_Str()) == 923)
				last = joint;

		// assimp kept the bones of the last skin, so both ways have to agree for that node
		const std::vector<const aiMesh*> meshes = recursive.GetMeshes(last);
		const SkinData fromFile = AnimationImporter::BuildSkin(meshes, recursive.set->skeleton, last, 2.0f, &recursive.sharedSkins.at(last));
		const SkinData fromBones = AnimationImporter::BuildSkin(meshes, recursive.set->skeleton, last, 2.0f);

		REQUIRE(fromFile.palette.size() == fromBones.palette.size());

		for (size_t i = 0; i < fromFile.palette.size(); i++)
		{
			CHECK(fromFile.palette[i].joint == fromBones.palette[i].joint);

			for (int row = 0; row < 4; row++)
				for (int column = 0; column < 4; column++)
					CHECK(fromFile.palette[i].inverseBind.m[row][column] == doctest::Approx(fromBones.palette[i].inverseBind.m[row][column]));
		}
	}
}
