// skeletons, clips, playback and import. None of it needs a GPU
#include "TestApplication.h"

#include "Animation/AnimationImporter.h"
#include "Animation/AnimationPose.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/RangeAllocator.h"
#include "Scene/SkinMatrixStorage.h"

#include <doctest/doctest.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>
#include <crtdbg.h>

namespace
{
	using namespace DirectX;

	constexpr float epsilon = 1e-4f;

	// bind matrix of models with a Z up root, whose vertices are Z up too
	const XMMATRIX zUp(
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, -1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);

	float GetDifference(FXMMATRIX a, CXMMATRIX b)
	{
		float difference = 0.0f;

		for (int i = 0; i < 4; i++)
		{
			XMFLOAT4 row;
			XMStoreFloat4(&row, XMVectorAbs(XMVectorSubtract(a.r[i], b.r[i])));
			difference = std::max({ difference, row.x, row.y, row.z, row.w });
		}

		return difference;
	}

	bool IsNear(const XMFLOAT3& a, const XMFLOAT3& b, float tolerance = epsilon)
	{
		return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance && std::abs(a.z - b.z) <= tolerance;
	}

	// same rotation, the sign of a quaternion does not matter
	bool IsSameRotation(const XMFLOAT4& a, const XMFLOAT4& b)
	{
		return std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) >= 1.0f - epsilon;
	}

	XMFLOAT4 AroundZ(float angle)
	{
		return { 0.0f, 0.0f, std::sin(angle / 2.0f), std::cos(angle / 2.0f) };
	}

	AnimationClip CreateMoveClip(const std::string& name, std::uint32_t joint, float from, float to, float duration)
	{
		JointTrack track;
		track.joint = joint;
		track.positions.times = { 0.0f, duration };
		track.positions.values = { { from, 0.0f, 0.0f }, { to, 0.0f, 0.0f } };

		return { name, duration, { track } };
	}

	// root, child one unit along x, grandchild one unit further. The clips move the root along x
	std::shared_ptr<const AnimationSet> CreateSet()
	{
		std::vector<Joint> joints(3);
		joints[0].name = "root";
		joints[1] = { "child", 0, {} };
		joints[1].bindTransform.position = { 1.0f, 0.0f, 0.0f };
		joints[2] = { "grandchild", 1, {} };
		joints[2].bindTransform.position = { 1.0f, 0.0f, 0.0f };

		std::shared_ptr<AnimationSet> set = std::make_shared<AnimationSet>();
		set->skeleton = Skeleton(std::move(joints));
		set->clips.push_back(CreateMoveClip("move", 0, 0.0f, 10.0f, 1.0f));
		set->clips.push_back(CreateMoveClip("far", 0, 100.0f, 100.0f, 1.0f));
		set->clips.push_back(CreateMoveClip("back", 0, -20.0f, -20.0f, 1.0f));

		return set;
	}

	float GetRootX(const AnimatorComponent& animator)
	{
		return XMVectorGetX(animator.GetModelMatrices().at(0).r[3]);
	}

	float SamplePositionX(const AnimationKeys<XMFLOAT3>& keys, float time)
	{
		const Skeleton skeleton(std::vector<Joint>(1));

		AnimationClip clip;
		clip.tracks.push_back({ 0, keys, {}, {} });

		AnimationPose pose;
		pose.Sample(skeleton, clip, time);

		return pose.joints[0].position.x;
	}

	struct Scenario
	{
		TestApplication application;
		Entity root;
		std::shared_ptr<const AnimationSet> set = CreateSet();

		Scenario(const Scenario&) = delete;
		Scenario& operator=(const Scenario&) = delete;

		Scenario()
		{
			root = application.scene.CreateEntity("root");
			application.scene.GetRegistry().Add<AnimatorComponent>(root, set);
		}

		AnimatorComponent& Animator()
		{
			return application.scene.GetRegistry().Get<AnimatorComponent>(root);
		}

		Entity CreateSkin()
		{
			const Entity entity = application.scene.CreateEntity("skin");
			application.scene.SetParent(entity, root);

			SkinComponent& skin = application.scene.GetRegistry().Add<SkinComponent>(entity);
			skin.animator = root;
			skin.palette.push_back({ 2, {} });
			XMStoreFloat4x4(&skin.palette[0].inverseBind, XMMatrixTranslation(-2.0f, 0.0f, 0.0f));
			skin.jointBounds.emplace_back(1.0f);

			return entity;
		}

		Entity CreateAttachment(std::uint32_t joint, FXMMATRIX offset, bool isChild)
		{
			const Entity entity = application.scene.CreateEntity("attachment");

			if (isChild)
				application.scene.SetParent(entity, root);

			JointAttachmentComponent& attachment = application.scene.GetRegistry().Add<JointAttachmentComponent>(entity);
			attachment.animator = root;
			attachment.joint = joint;
			attachment.offset = offset;

			return entity;
		}
	};

#ifdef _DEBUG
	size_t allocationCount = 0;
	DWORD countedThread = 0;

	int CountAllocations(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
	{
		if (type != _HOOK_FREE && GetCurrentThreadId() == countedThread)
			allocationCount++;

		return TRUE;
	}
#endif

	struct Model
	{
		Assimp::Importer importer;
		const aiScene* scene = nullptr;
		std::shared_ptr<const AnimationSet> set;

		struct Skinned
		{
			std::vector<const aiMesh*> meshes;
			SkinData skin;
		};

		std::vector<Skinned> skins;

		Model(const Model&) = delete;
		Model& operator=(const Model&) = delete;

		Model(const std::string& name, float scale)
		{
			const std::string file = "Models/glTF/" + name + "/glTF/" + name + ".gltf";

			scene = AnimationImporter::ReadScene(importer, AudioTestTools::GetAssetPath(file));
			REQUIRE_MESSAGE(scene != nullptr, importer.GetErrorString());

			set = AnimationImporter::LoadAnimationSet("Assets/" + file, scale);

			const std::vector<const aiNode*> nodes = AnimationImporter::GetJointNodes(*scene);
			REQUIRE(nodes.size() == set->skeleton.GetJointCount());

			for (std::uint32_t i = 0; i < nodes.size(); i++)
			{
				Skinned skinned;
				bool hasBones = false;

				for (unsigned int mesh = 0; mesh < nodes[i]->mNumMeshes; mesh++)
				{
					skinned.meshes.push_back(scene->mMeshes[nodes[i]->mMeshes[mesh]]);
					hasBones = hasBones || skinned.meshes.back()->HasBones();
				}

				if (!hasBones)
					continue;

				skinned.skin = AnimationImporter::BuildSkin(skinned.meshes, set->skeleton, i, scale);
				skins.push_back(std::move(skinned));
			}
		}

		std::vector<XMMATRIX> GetModelMatrices(const AnimationClip* clip, float time) const
		{
			AnimationPose pose;

			if (clip == nullptr)
				pose.SetBindPose(set->skeleton);
			else
				pose.Sample(set->skeleton, *clip, time);

			std::vector<XMMATRIX> matrices;
			pose.CalculateModelMatrices(set->skeleton, matrices);

			return matrices;
		}

		// skins on the CPU. Checks that every vertex lies inside the box of the joint boxes
		std::vector<XMFLOAT3> Skin(const std::vector<XMMATRIX>& joints, size_t& outside) const
		{
			std::vector<XMFLOAT3> result;

			for (const Skinned& skinned : skins)
			{
				std::vector<XMMATRIX> matrices;
				BoundingBox box;

				for (size_t i = 0; i < skinned.skin.palette.size(); i++)
				{
					const SkinPaletteEntry& entry = skinned.skin.palette[i];

					matrices.push_back(XMLoadFloat4x4(&entry.inverseBind) * joints.at(entry.joint));
					box.Add(skinned.skin.jointBounds[i].GetTransformed(joints.at(entry.joint)));
				}

				const float tolerance = epsilon * std::max({ box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z });

				for (size_t meshIndex = 0; meshIndex < skinned.meshes.size(); meshIndex++)
					for (unsigned int i = 0; i < skinned.meshes[meshIndex]->mNumVertices; i++)
					{
						const aiVector3D& source = skinned.meshes[meshIndex]->mVertices[i];
						const XMVECTOR position = XMVectorScale(XMVectorSet(source.x, source.y, source.z, 0.0f), set->scale);
						const VertexInfluences& vertex = skinned.skin.meshes[meshIndex][i];

						XMVECTOR sum = XMVectorZero();

						for (size_t influence = 0; influence < 4; influence++)
							sum = XMVectorAdd(sum, XMVectorScale(XMVector3Transform(position, matrices.at(vertex.indices[influence])), vertex.weights[influence]));

						XMFLOAT3 skinnedPosition;
						XMStoreFloat3(&skinnedPosition, sum);
						result.push_back(skinnedPosition);

						if (skinnedPosition.x < box.min.x - tolerance || skinnedPosition.x > box.max.x + tolerance ||
							skinnedPosition.y < box.min.y - tolerance || skinnedPosition.y > box.max.y + tolerance ||
							skinnedPosition.z < box.min.z - tolerance || skinnedPosition.z > box.max.z + tolerance)
							outside++;
					}
			}

			return result;
		}
	};

	// expectedBind is the skinning matrix of the first skin in the bind pose, taken from the file
	void CheckModel(const std::string& name, FXMMATRIX expectedBind)
	{
		CAPTURE(name);

		const Model model(name, 1.0f);
		const Model scaled(name, 0.01f);

		REQUIRE(!model.skins.empty());
		REQUIRE(model.skins.size() == scaled.skins.size());

		size_t badWeights = 0;
		size_t badIndices = 0;

		for (const Model::Skinned& skinned : model.skins)
			for (size_t meshIndex = 0; meshIndex < skinned.meshes.size(); meshIndex++)
			{
				REQUIRE(skinned.skin.meshes[meshIndex].size() == skinned.meshes[meshIndex]->mNumVertices);

				for (const VertexInfluences& vertex : skinned.skin.meshes[meshIndex])
				{
					float sum = 0.0f;

					for (size_t i = 0; i < 4; i++)
					{
						sum += vertex.weights[i];

						if (vertex.indices[i] >= skinned.skin.palette.size() || vertex.weights[i] < 0.0f)
							badIndices++;
					}

					if (std::abs(sum - 1.0f) > epsilon)
						badWeights++;
				}
			}

		// no vertex may have lost its weights on the way
		for (const Model::Skinned& skinned : model.skins)
			for (const aiMesh* mesh : skinned.meshes)
			{
				std::vector<float> sums(mesh->mNumVertices, 0.0f);

				for (unsigned int bone = 0; bone < mesh->mNumBones; bone++)
					for (unsigned int i = 0; i < mesh->mBones[bone]->mNumWeights; i++)
						sums.at(mesh->mBones[bone]->mWeights[i].mVertexId) += mesh->mBones[bone]->mWeights[i].mWeight;

				CHECK(std::ranges::all_of(sums, [](float sum) { return std::abs(sum - 1.0f) < 1e-3f; }));
			}

		CHECK(badWeights == 0);
		CHECK(badIndices == 0);

		// The nodes of all these files are in the bind pose: all joints of a skin have the same matrix.
		// It is the identity only if the vertices are authored in the space of the scene root
		{
			const std::vector<XMMATRIX> joints = model.GetModelMatrices(nullptr, 0.0f);
			float spread = 0.0f;

			for (const Model::Skinned& skinned : model.skins)
			{
				const XMMATRIX first = XMLoadFloat4x4(&skinned.skin.palette.at(0).inverseBind) * joints.at(skinned.skin.palette.at(0).joint);

				for (const SkinPaletteEntry& entry : skinned.skin.palette)
					spread = std::max(spread, GetDifference(XMLoadFloat4x4(&entry.inverseBind) * joints.at(entry.joint), first));
			}

			CHECK(spread < 2e-3f);

			const SkinPaletteEntry& entry = model.skins.front().skin.palette.at(0);
			const XMMATRIX bind = XMLoadFloat4x4(&entry.inverseBind) * joints.at(entry.joint);

			CHECK(GetDifference(bind, expectedBind) < 2e-3f);
		}

		size_t outside = 0;
		size_t unscaled = 0;

		for (size_t clip = 0; clip < model.set->clips.size(); clip++)
		{
			const float duration = model.set->clips[clip].duration;

			CHECK(duration > 0.0f);

			for (const float part : { 0.0f, 0.13f, 0.5f, 0.77f, 1.0f })
			{
				const std::vector<XMFLOAT3> full = model.Skin(model.GetModelMatrices(&model.set->clips[clip], part * duration), outside);
				const std::vector<XMFLOAT3> little = scaled.Skin(scaled.GetModelMatrices(&scaled.set->clips[clip], part * duration), outside);

				REQUIRE(full.size() == little.size());

				float size = 0.0f;

				for (const XMFLOAT3& position : full)
					size = std::max({ size, std::abs(position.x), std::abs(position.y), std::abs(position.z) });

				for (size_t i = 0; i < full.size(); i++)
					if (!IsNear({ little[i].x * 100.0f, little[i].y * 100.0f, little[i].z * 100.0f }, full[i], epsilon * size))
						unscaled++;
			}
		}

		CHECK(outside == 0);
		CHECK(unscaled == 0);
	}

	const AnimationClip& FindClip(const AnimationSet& set, const std::string& name)
	{
		const std::uint32_t clip = set.FindClip(name);
		REQUIRE(clip != AnimationSet::noClip);

		return set.clips[clip];
	}

	aiNode* CreateNode(const char* name, aiNode* parent)
	{
		aiNode* node = new aiNode(name);
		node->mParent = parent;

		return node;
	}
}

TEST_SUITE("Animation")
{
	TEST_CASE("Keys are sampled with their interpolation")
	{
		AnimationKeys<XMFLOAT3> keys;
		keys.times = { 1.0f, 3.0f };
		keys.values = { { 2.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f } };

		CHECK(SamplePositionX(keys, 0.0f) == 2.0f);
		CHECK(SamplePositionX(keys, 1.0f) == 2.0f);
		CHECK(SamplePositionX(keys, 2.0f) == doctest::Approx(4.0f));
		CHECK(SamplePositionX(keys, 3.0f) == 6.0f);
		CHECK(SamplePositionX(keys, 9.0f) == 6.0f);

		keys.interpolation = AnimationInterpolation::Step;
		CHECK(SamplePositionX(keys, 2.99f) == 2.0f);
		CHECK(SamplePositionX(keys, 3.0f) == 6.0f);

		// flat tangents give a smooth step, tangents of 2 units per second a straight line
		keys.interpolation = AnimationInterpolation::Cubic;
		keys.inTangents = { {}, {} };
		keys.outTangents = { {}, {} };
		CHECK(SamplePositionX(keys, 1.5f) == doctest::Approx(2.0f + 4.0f * (3.0f * 0.0625f - 2.0f * 0.015625f)));

		keys.inTangents = { { 2.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f } };
		keys.outTangents = keys.inTangents;
		CHECK(SamplePositionX(keys, 1.5f) == doctest::Approx(3.0f));
		CHECK(SamplePositionX(keys, 0.0f) == 2.0f);
		CHECK(SamplePositionX(keys, 4.0f) == 6.0f);

		keys = {};
		keys.times = { 1.0f };
		keys.values = { { 5.0f, 0.0f, 0.0f } };
		CHECK(SamplePositionX(keys, 0.0f) == 5.0f);
		CHECK(SamplePositionX(keys, 2.0f) == 5.0f);
	}

	TEST_CASE("Blending takes the shortest path")
	{
		AnimationPose pose, other;
		pose.joints.resize(1);
		other.joints.resize(1);

		pose.joints[0].rotation = AroundZ(0.2f);
		other.joints[0].rotation = AroundZ(0.6f);
		other.joints[0].rotation = { -other.joints[0].rotation.x, -other.joints[0].rotation.y, -other.joints[0].rotation.z, -other.joints[0].rotation.w };

		pose.Blend(other, 0.5f);

		CHECK(IsSameRotation(pose.joints[0].rotation, AroundZ(0.4f)));
	}

	TEST_CASE("Model matrices follow the hierarchy")
	{
		const std::shared_ptr<const AnimationSet> set = CreateSet();

		AnimationPose pose;
		pose.SetBindPose(set->skeleton);
		pose.joints[0].rotation = AroundZ(XM_PIDIV2);
		pose.joints[0].position = { 0.0f, 0.0f, 3.0f };
		pose.joints[1].scale = { 2.0f, 2.0f, 2.0f };

		std::vector<XMMATRIX> matrices;
		pose.CalculateModelMatrices(set->skeleton, matrices);

		XMFLOAT3 child, grandchild;
		XMStoreFloat3(&child, matrices[1].r[3]);
		XMStoreFloat3(&grandchild, matrices[2].r[3]);

		CHECK(IsNear(child, { 0.0f, 1.0f, 3.0f }));
		CHECK(IsNear(grandchild, { 0.0f, 3.0f, 3.0f }));

		CHECK_THROWS(Skeleton({ { "a", 1, {} }, { "b", Joint::none, {} } }));
	}

	TEST_CASE("Looping wraps and other clips end")
	{
		Scenario scenario;
		AnimatorComponent& animator = scenario.Animator();

		CHECK_FALSE(animator.IsPlaying());
		CHECK_THROWS(animator.Play("missing"));

		animator.Play("move");
		animator.Update(1000.25f);
		CHECK(animator.GetTime() == doctest::Approx(0.25f));
		CHECK(GetRootX(animator) == doctest::Approx(2.5f));

		animator.SetSpeed(-1.0f);
		animator.Update(0.5f);
		CHECK(animator.GetTime() == doctest::Approx(0.75f));

		animator.Update(1000.0f);
		CHECK(animator.GetTime() == doctest::Approx(0.75f));
		CHECK(animator.IsPlaying());
		CHECK_FALSE(animator.HasFinished());

		animator.SetSpeed(1.0f);
		animator.Stop();
		animator.Play("move", 0.0f, false);
		animator.Update(5.0f);
		CHECK(animator.GetTime() == 1.0f);
		CHECK(GetRootX(animator) == doctest::Approx(10.0f));
		CHECK(animator.HasFinished());
		CHECK_FALSE(animator.IsPlaying());

		const std::uint64_t revision = animator.GetPoseRevision();
		animator.Update(1.0f);
		CHECK(animator.GetPoseRevision() == revision);

		// playing a finished clip starts it again
		animator.Play("move", 0.0f, false);
		CHECK(animator.GetTime() == 0.0f);

		// backwards from the end
		animator.Stop();
		animator.Play("move", 0.0f, false, -1.0f);
		CHECK(animator.GetTime() == 1.0f);
		animator.Update(0.4f);
		CHECK(animator.GetTime() == doctest::Approx(0.6f));
		animator.Update(2.0f);
		CHECK(animator.GetTime() == 0.0f);
		CHECK(animator.HasFinished());

		animator.Stop();
		animator.Update(0.1f);
		CHECK(GetRootX(animator) == 0.0f);
	}

	TEST_CASE("Cross-fades don't jump")
	{
		Scenario scenario;
		AnimatorComponent& animator = scenario.Animator();

		animator.Play("far");
		animator.Update(0.1f);
		CHECK(GetRootX(animator) == doctest::Approx(100.0f));

		auto getWeightSum = [&]()
			{
				float sum = 0.0f;

				for (const AnimatorComponent::PlayingClip& playing : animator.GetPlayingClips())
					sum += playing.weight;

				return sum;
			};

		animator.Play("back", 1.0f);
		animator.Update(0.0f);
		CHECK(GetRootX(animator) == doctest::Approx(100.0f));

		animator.Update(0.25f);
		CHECK(GetRootX(animator) == doctest::Approx(70.0f));
		CHECK(getWeightSum() == doctest::Approx(1.0f));

		// interrupted by a third clip
		animator.Play("move", 0.5f);
		animator.SetPaused(false);
		animator.Update(0.0f);
		CHECK(GetRootX(animator) == doctest::Approx(70.0f));
		CHECK(animator.GetPlayingClips().size() == 3);

		animator.Update(0.25f);
		CHECK(getWeightSum() == doctest::Approx(1.0f));
		CHECK(GetRootX(animator) == doctest::Approx(0.5f * 70.0f + 0.5f * 2.5f));

		animator.Update(0.3f);
		CHECK(animator.GetPlayingClips().size() == 1);
		CHECK(animator.GetPlayingClips().front().weight == 1.0f);
		CHECK(GetRootX(animator) == doctest::Approx(5.5f));
	}

	TEST_CASE("Starting clips during fades keeps their number limited")
	{
		auto set = std::make_shared<AnimationSet>();
		std::vector<Joint> joints(1);
		joints[0].name = "root";
		set->skeleton = Skeleton(std::move(joints));

		for (int i = 0; i < 20; i++)
			set->clips.push_back(CreateMoveClip(std::to_string(i), 0, static_cast<float>(i), static_cast<float>(i), 1.0f));

		AnimatorComponent animator(set);

		for (std::uint32_t i = 0; i < 20; i++)
		{
			animator.Play(i, 1.0f);
			animator.Update(0.1f);

			float totalWeight = 0.0f;

			for (const AnimatorComponent::PlayingClip& playing : animator.GetPlayingClips())
				totalWeight += playing.weight;

			CHECK(animator.GetPlayingClips().size() <= AnimatorComponent::maxPlayingClips);
			CHECK(totalWeight == doctest::Approx(1.0f));
		}

		CHECK(animator.GetPlayingClips().size() == AnimatorComponent::maxPlayingClips);
		CHECK(animator.GetPlayingClips().back().clip == 19);

		animator.Update(2.0f);

		CHECK(animator.GetPlayingClips().size() == 1);
	}

	TEST_CASE("Blends keep the times of their clips")
	{
		AnimatorComponent animator(CreateSet());
		animator.SetBlend(0, 1, 0.25f);
		animator.Update(0.5f);

		REQUIRE(animator.GetPlayingClips().size() == 2);
		const float time = animator.GetPlayingClips()[0].time;
		const std::uint64_t revision = animator.GetPoseRevision();

		animator.SetBlend(0, 1, 0.75f);

		CHECK(animator.GetPlayingClips()[0].time == time);
		CHECK(animator.GetPlayingClips()[0].weight == doctest::Approx(0.25f));
		CHECK(animator.GetPlayingClips()[1].weight == doctest::Approx(0.75f));

		animator.Update(0.0f);

		CHECK(animator.GetPoseRevision() != revision);
	}

	TEST_CASE("Ranges are reused and merged")
	{
		RangeAllocator allocator;

		CHECK(allocator.Allocate(10) == 0);
		CHECK(allocator.Allocate(5) == 10);
		CHECK(allocator.Allocate(10) == 15);

		allocator.Free(0, 10);
		CHECK(allocator.Allocate(4) == 0);
		CHECK(allocator.Allocate(8) == 25); // the gap of 6 is too small
		CHECK(allocator.Allocate(6) == 4);

		allocator.Free(10, 5);
		allocator.Free(4, 6);
		CHECK(allocator.Allocate(11) == 4); // both merged

		allocator.Free(25, 8);
		CHECK(allocator.GetEnd() == 25);

		allocator.Free(4, 11);
		allocator.Free(15, 10);
		CHECK(allocator.GetEnd() == 4); // free ranges at the end are given up

		CHECK_THROWS(allocator.Free(4, 1));
		allocator.Free(0, 4);
		CHECK(allocator.GetEnd() == 0);
	}

	TEST_CASE("Skin matrices are kept complete for the upload")
	{
		SkinMatrixStorage storage;
		const std::vector<XMMATRIX> moved(3, XMMatrixTranslation(1.0f, 0.0f, 0.0f));

		// without matrices the skin must not read garbage
		CHECK(storage.Set(2, {}, 3, 0));
		CHECK(storage.GetOffsets()[2] == 0);
		CHECK(GetDifference(storage.GetMatrices().at(2), XMMatrixIdentity()) == 0.0f);
		storage.ClearChanges();

		CHECK_FALSE(storage.Set(2, {}, 3, 0));
		CHECK(storage.GetChangedMatrices().empty());

		CHECK(storage.Set(2, moved, 3, 1));
		CHECK(storage.GetChangedMatrices().size() == 1);
		CHECK(storage.GetChangedOffsets().empty());
		CHECK_FALSE(storage.Set(2, moved, 3, 1));

		CHECK(storage.Set(0, moved, 3, 1));
		CHECK(storage.GetOffsets()[0] == 3);
		CHECK(storage.GetMatrices().size() == 6);

		// a reused scene index gets fresh matrices, even with the same count and revision
		storage.Release(2);
		storage.ClearChanges();
		CHECK(storage.Set(2, {}, 3, 1));
		CHECK(storage.GetOffsets()[2] == 0);
		CHECK(storage.GetChangedOffsets().size() == 1);
		CHECK(GetDifference(storage.GetMatrices().at(0), XMMatrixIdentity()) == 0.0f);
		CHECK(GetDifference(storage.GetMatrices().at(3), moved[0]) == 0.0f);

		storage.Release(0);
		storage.Release(2);
		storage.Release(7);
		CHECK(storage.Set(1, moved, 3, 1));
		CHECK(storage.GetOffsets()[1] == 0);
	}

	// models without bones and animations have to look as they did before skinning
	TEST_CASE("Static models are read as before")
	{
		for (const char* name : { "DamagedHelmet", "BoxTextured", "NormalTangentTest", "Duck" })
		{
			CAPTURE(name);

			const std::string file = std::string("../../Assets/Models/glTF/") + name + "/glTF/" + name + ".gltf";

			Assimp::Importer before;
			const aiScene* expected = before.ReadFile(file,
				aiProcess_ConvertToLeftHanded | aiProcess_Triangulate | aiProcess_SortByPType | aiProcess_GenNormals |
				aiProcess_CalcTangentSpace | aiProcess_GenUVCoords | aiProcess_OptimizeMeshes | aiProcess_ValidateDataStructure);

			Assimp::Importer after;
			const aiScene* actual = AnimationImporter::ReadScene(after, file);

			REQUIRE(expected != nullptr);
			REQUIRE(actual != nullptr);
			REQUIRE(actual->mNumMeshes == expected->mNumMeshes);

			for (unsigned int i = 0; i < expected->mNumMeshes; i++)
			{
				const aiMesh& a = *expected->mMeshes[i];
				const aiMesh& b = *actual->mMeshes[i];

				REQUIRE(a.mNumVertices == b.mNumVertices);
				REQUIRE(a.mNumFaces == b.mNumFaces);

				const auto isSame = [&](const aiVector3D* left, const aiVector3D* right)
					{
						if (left == nullptr || right == nullptr)
							return left == right;

						return memcmp(left, right, a.mNumVertices * sizeof(aiVector3D)) == 0;
					};

				CHECK(isSame(a.mVertices, b.mVertices));
				CHECK(isSame(a.mNormals, b.mNormals));
				CHECK(isSame(a.mTangents, b.mTangents));
				CHECK(isSame(a.mBitangents, b.mBitangents));
				CHECK(isSame(a.mTextureCoords[0], b.mTextureCoords[0]));

				for (unsigned int face = 0; face < a.mNumFaces; face++)
					REQUIRE(a.mFaces[face] == b.mFaces[face]);
			}
		}
	}

	TEST_CASE("Skins and attachments follow the animator")
	{
		Scenario scenario;
		Scene& scene = scenario.application.scene;
		Registry& registry = scene.GetRegistry();

		const Entity skinEntity = scenario.CreateSkin();
		const Entity child = scenario.CreateAttachment(1, XMMatrixTranslation(0.0f, 1.0f, 0.0f), true);
		const Entity loose = scenario.CreateAttachment(2, XMMatrixTranslation(0.0f, 0.0f, 1.0f), false);

		scenario.Animator().Play("move");
		scenario.application.Step(0.5f);

		const SkinComponent& skin = registry.Get<SkinComponent>(skinEntity);

		REQUIRE(skin.matrices.size() == 1);
		CHECK(GetDifference(skin.matrices[0], XMMatrixTranslation(5.0f, 0.0f, 0.0f)) < epsilon);
		CHECK(IsNear(skin.boundingBox.min, { 6.0f, -1.0f, -1.0f }));
		CHECK(IsNear(skin.boundingBox.max, { 8.0f, 1.0f, 1.0f }));

		CHECK(IsNear(scenario.application.GetTransform(child).GetWorldPosition(), { 6.0f, 1.0f, 0.0f }));
		CHECK(IsNear(scenario.application.GetTransform(loose).GetWorldPosition(), { 7.0f, 0.0f, 1.0f }));

		// the root moves and turns while the animation is paused
		scenario.Animator().SetPaused(true);
		scenario.application.GetTransform(scenario.root).SetPosition({ 0.0f, 0.0f, 10.0f });
		scenario.application.GetTransform(scenario.root).SetQuaternionRotation(XMQuaternionRotationRollPitchYaw(0.0f, 0.0f, XM_PIDIV2));

		// attachments which are no children see the movement in the next step
		scenario.application.Step(0.1f);

		CHECK(IsNear(scenario.application.GetTransform(child).GetWorldPosition(), { -1.0f, 6.0f, 10.0f }));
		CHECK(IsNear(scenario.application.GetTransform(loose).GetWorldPosition(), { 0.0f, 7.0f, 11.0f }));

		// nothing is marked as changed when nothing moves
		scene.UpdateAnimations(0.1f);
		CHECK_FALSE(scenario.application.GetTransform(child).IsChanged());
		CHECK_FALSE(scenario.application.GetTransform(loose).IsChanged());
	}

	TEST_CASE("Paused animators change nothing")
	{
		Scenario scenario;
		const Entity skinEntity = scenario.CreateSkin();

		scenario.Animator().Play("move");
		scenario.application.Step(0.25f);
		scenario.Animator().SetPaused(true);

		const std::uint64_t poseRevision = scenario.Animator().GetPoseRevision();
		const std::uint64_t skinRevision = scenario.application.scene.GetRegistry().Get<SkinComponent>(skinEntity).revision;

		scenario.application.Step(0.25f);

		CHECK(scenario.Animator().GetPoseRevision() == poseRevision);
		CHECK(scenario.application.scene.GetRegistry().Get<SkinComponent>(skinEntity).revision == skinRevision);
		CHECK(scenario.Animator().GetTime() == doctest::Approx(0.25f));

		// a skin added later still gets the pose
		const Entity late = scenario.CreateSkin();
		scenario.application.Step(0.25f);
		CHECK(scenario.application.scene.GetRegistry().Get<SkinComponent>(late).matrices.size() == 1);
	}

#ifdef _DEBUG
	TEST_CASE("Playing does not allocate")
	{
		Scenario scenario;
		scenario.CreateSkin();
		scenario.CreateAttachment(1, XMMatrixIdentity(), true);
		scenario.CreateAttachment(2, XMMatrixIdentity(), false);

		scenario.Animator().Play("move");
		scenario.application.Step(0.1f);
		scenario.Animator().Play("far", 100.0f);

		for (int i = 0; i < 3; i++)
			scenario.application.scene.UpdateAnimations(0.1f);

		countedThread = GetCurrentThreadId();
		allocationCount = 0;
		const _CRT_ALLOC_HOOK previousHook = _CrtSetAllocHook(CountAllocations);

		for (int i = 0; i < 20; i++)
			scenario.application.scene.UpdateAnimations(0.1f);

#pragma warning(push)
#pragma warning(disable:5039) // the previous hook is declared without noexcept by the CRT
		_CrtSetAllocHook(previousHook);
#pragma warning(pop)

		CHECK(allocationCount == 0);
	}
#endif

	TEST_CASE("Destroyed animators are harmless")
	{
		Scenario scenario;
		Scene& scene = scenario.application.scene;

		const Entity skinEntity = scenario.CreateSkin();
		const Entity attachment = scenario.CreateAttachment(2, XMMatrixIdentity(), false);

		scenario.Animator().Play("move");
		scenario.application.Step(0.5f);

		// the skin is a child, without this it would be destroyed too
		scene.SetParent(skinEntity, {});
		scene.DestroyEntity(scenario.root);

		// the animator is removed at the end of this step
		scenario.application.Step(0.1f);
		const XMFLOAT3 position = scenario.application.GetTransform(attachment).GetWorldPosition();

		scenario.application.Step(0.1f);

		REQUIRE_FALSE(scene.IsAlive(scenario.root));
		CHECK(scene.GetRegistry().Get<SkinComponent>(skinEntity).matrices.size() == 1);
		CHECK(IsNear(scenario.application.GetTransform(attachment).GetWorldPosition(), position));
	}

	TEST_CASE("Duplicate and empty names")
	{
		aiScene scene;
		scene.mRootNode = CreateNode("", nullptr);
		scene.mRootNode->mNumChildren = 2;
		scene.mRootNode->mChildren = new aiNode * [2] { CreateNode("twin", scene.mRootNode), CreateNode("twin", scene.mRootNode) };

		aiNodeAnim* channel = new aiNodeAnim;
		channel->mNodeName = "twin";
		channel->mNumPositionKeys = 1;
		channel->mPositionKeys = new aiVectorKey[1];
		channel->mPositionKeys[0] = aiVectorKey(0.0, aiVector3D(1.0f, 2.0f, 3.0f));

		aiAnimation* animation = new aiAnimation;
		animation->mTicksPerSecond = 1000.0;
		animation->mDuration = 500.0;
		animation->mNumChannels = 1;
		animation->mChannels = new aiNodeAnim * [1] { channel };

		scene.mNumAnimations = 1;
		scene.mAnimations = new aiAnimation * [1] { animation };

		const AnimationSet set = AnimationImporter::Import(scene, 2.0f);

		CHECK(set.skeleton.GetJointCount() == 3);
		CHECK(set.skeleton.FindJoint("twin") == 1);
		REQUIRE(set.clips.size() == 1);
		REQUIRE(set.clips[0].tracks.size() == 1);
		CHECK(set.clips[0].tracks[0].joint == 1);
		CHECK(set.clips[0].duration == doctest::Approx(0.5f));
		CHECK(IsNear(set.clips[0].tracks[0].positions.values.at(0), { 2.0f, 4.0f, 6.0f }));
	}

	TEST_CASE("Vertices without weights follow their node")
	{
		aiMesh mesh;
		mesh.mNumVertices = 2;
		mesh.mVertices = new aiVector3D[2]{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 2.0f, 0.0f } };

		aiBone* bone = new aiBone;
		bone->mName = "child";
		bone->mNumWeights = 1;
		bone->mWeights = new aiVertexWeight[1]{ { 0, 0.5f } };

		mesh.mNumBones = 1;
		mesh.mBones = new aiBone * [1] { bone };

		const std::shared_ptr<const AnimationSet> set = CreateSet();
		const aiMesh* meshes[] = { &mesh };

		const SkinData skin = AnimationImporter::BuildSkin(meshes, set->skeleton, 2, 1.0f);

		REQUIRE(skin.palette.size() == 2);
		CHECK(skin.palette[0].joint == 1);
		CHECK(skin.palette[1].joint == 2);
		CHECK(skin.meshes[0][0].weights[0] == 1.0f);
		CHECK(skin.meshes[0][1].indices[0] == 1);
		CHECK(skin.meshes[0][1].weights[0] == 1.0f);
		CHECK(IsNear(skin.jointBounds[1].min, { 0.0f, 2.0f, 0.0f }));
		CHECK(IsNear(skin.jointBounds[1].max, { 0.0f, 2.0f, 0.0f }));
	}

	TEST_CASE("Sets are read once while someone holds them")
	{
		const char* path = "Assets/Models/glTF/Fox/glTF/Fox.gltf";

		const std::shared_ptr<const AnimationSet> first = AnimationImporter::LoadAnimationSet(path, 1.0f);

		CHECK(AnimationImporter::LoadAnimationSet(path, 1.0f) == first);
		CHECK(AnimationImporter::LoadAnimationSet(path, 0.5f) != first);

		REQUIRE(first->clips.size() == 3);
		CHECK(FindClip(*first, "Survey").duration == doctest::Approx(3.4166667f));
		CHECK(FindClip(*first, "Walk").duration == doctest::Approx(0.7083333f));
		CHECK(FindClip(*first, "Run").duration == doctest::Approx(1.1583333f));
	}

	TEST_CASE("Step and cubic spline keys are read from glTF")
	{
		const std::string file = "Models/glTF/InterpolationTest/glTF/InterpolationTest.gltf";

		const std::shared_ptr<const AnimationSet> set = AnimationImporter::LoadAnimationSet("Assets/" + file, 1.0f);

		Assimp::Importer importer;
		const aiScene* scene = AnimationImporter::ReadScene(importer, AudioTestTools::GetAssetPath(file));
		REQUIRE(scene != nullptr);

		// what assimp gives: only linear keys, with the values of the cubic splines
		const AnimationSet linear = AnimationImporter::Import(*scene, 1.0f);

		REQUIRE(set->clips.size() == 9);
		REQUIRE(linear.clips.size() == 9);

		for (size_t clipIndex = 0; clipIndex < set->clips.size(); clipIndex++)
		{
			const AnimationClip& clip = set->clips[clipIndex];
			CAPTURE(clip.name);

			const AnimationInterpolation expected = clip.name.starts_with("Step") ? AnimationInterpolation::Step :
				clip.name.starts_with("Cubic") ? AnimationInterpolation::Cubic : AnimationInterpolation::Linear;

			REQUIRE(clip.tracks.size() == 1);
			const JointTrack& track = clip.tracks[0];
			const JointTrack& imported = linear.clips[clipIndex].tracks.at(0);

			if (clip.name.ends_with("Translation"))
			{
				CHECK(track.positions.interpolation == expected);
				REQUIRE(track.positions.values.size() == imported.positions.values.size());

				for (size_t i = 0; i < track.positions.values.size(); i++)
					CHECK(IsNear(track.positions.values[i], imported.positions.values[i]));
			}
			else if (clip.name.ends_with("Rotation"))
			{
				CHECK(track.rotations.interpolation == expected);
				REQUIRE(track.rotations.values.size() == imported.rotations.values.size());

				for (size_t i = 0; i < track.rotations.values.size(); i++)
					CHECK(IsSameRotation(track.rotations.values[i], imported.rotations.values[i]));

				if (expected == AnimationInterpolation::Cubic)
					CHECK(track.rotations.outTangents.size() == track.rotations.values.size());
			}
			else
			{
				CHECK(track.scales.interpolation == expected);
				REQUIRE(track.scales.values.size() == imported.scales.values.size());

				for (size_t i = 0; i < track.scales.values.size(); i++)
					CHECK(IsNear(track.scales.values[i], imported.scales.values[i]));
			}
		}
	}

	TEST_CASE("Fox") { CheckModel("Fox", XMMatrixIdentity()); }
	TEST_CASE("SimpleSkin") { CheckModel("SimpleSkin", XMMatrixIdentity()); }
	TEST_CASE("RiggedSimple") { CheckModel("RiggedSimple", zUp); }
	TEST_CASE("BrainStem") { CheckModel("BrainStem", zUp); }

	// Its 84 skins share one mesh. assimp keeps only the bones of the last one, so all of them
	// are posed by the last skeleton, which has this scale and position
	TEST_CASE("RecursiveSkeletons") { CheckModel("RecursiveSkeletons", XMMatrixScaling(0.09f, 0.09f, 0.09f) * XMMatrixTranslation(28.9f, 117.0f, 28.9f)); }

	TEST_CASE("CesiumMan")
	{
		CheckModel("CesiumMan", XMMATRIX(
			0.0f, 0.0f, -1.0f, 0.0f,
			1.0f, 0.0f, 0.0f, 0.0f,
			0.0f, -1.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f));
	}

	TEST_CASE("InterpolationTest has no skins")
	{
		const Model model("InterpolationTest", 1.0f);

		CHECK(model.skins.empty());
	}
}
