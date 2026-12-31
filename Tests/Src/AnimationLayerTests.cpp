// animation layers, bone masks and joint overrides
#include "TestApplication.h"

#include "Animation/AnimationImporter.h"
#include "Animation/AnimationPose.h"
#include "Animation/BoneMask.h"
#include "Scene/Components/AnimatorComponent.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	using namespace DirectX;

	enum Joints : std::uint32_t { hips, spine, arm, hand, otherArm, leg, foot };
	enum Clips : std::uint32_t { still, walk, wave, bend };

	XMFLOAT4 AroundX(float angle)
	{
		return { std::sin(angle / 2.0f), 0.0f, 0.0f, std::cos(angle / 2.0f) };
	}

	XMFLOAT4 AroundY(float angle)
	{
		return { 0.0f, std::sin(angle / 2.0f), 0.0f, std::cos(angle / 2.0f) };
	}

	XMFLOAT4 AroundZ(float angle)
	{
		return { 0.0f, 0.0f, std::sin(angle / 2.0f), std::cos(angle / 2.0f) };
	}

	// rotations of one second from the first to the second rotation
	JointTrack Turn(std::uint32_t joint, const XMFLOAT4& from, const XMFLOAT4& to)
	{
		JointTrack track;
		track.joint = joint;
		track.rotations.times = { 0.0f, 1.0f };
		track.rotations.values = { from, to };

		return track;
	}

	// hips with a spine, which has two arms, and a leg. walk turns the leg and both arms, wave only the arm and its hand,
	// bend the spine from 0.2 to 0.6
	std::shared_ptr<const AnimationSet> CreateBody()
	{
		const std::pair<const char*, std::uint32_t> names[] = {
			{ "hips", Joint::none }, { "spine", hips }, { "arm", spine }, { "hand", arm }, { "otherArm", spine }, { "leg", hips }, { "foot", leg } };

		std::vector<Joint> joints;

		for (const auto& [name, parent] : names)
		{
			Joint& joint = joints.emplace_back(Joint{ name, parent, {} });
			joint.bindTransform.position = { 0.0f, parent == Joint::none ? 0.0f : 1.0f, 0.0f };
		}

		std::shared_ptr<AnimationSet> set = std::make_shared<AnimationSet>();
		set->skeleton = Skeleton(std::move(joints));
		set->clips.push_back({ "still", 1.0f, { Turn(arm, AroundZ(0.5f), AroundZ(0.5f)) } });
		set->clips.push_back({ "walk", 1.0f, { Turn(leg, AroundX(0.3f), AroundX(0.9f)), Turn(arm, AroundX(0.4f), AroundX(0.4f)),
			Turn(otherArm, AroundX(0.4f), AroundX(0.4f)) } });
		set->clips.push_back({ "wave", 1.0f, { Turn(arm, AroundZ(1.0f), AroundZ(2.0f)), Turn(hand, AroundZ(0.5f), AroundZ(0.5f)) } });
		set->clips.push_back({ "bend", 1.0f, { Turn(spine, AroundX(0.2f), AroundX(0.6f)) } });

		return set;
	}

	XMMATRIX Local(const AnimatorComponent& animator, std::uint32_t joint)
	{
		const std::uint32_t parent = animator.GetAnimations()->skeleton.GetJoints()[joint].parent;
		const XMMATRIX& matrix = animator.GetModelMatrices().at(joint);

		return parent == Joint::none ? matrix : matrix * XMMatrixInverse(nullptr, animator.GetModelMatrices()[parent]);
	}

	// largest difference of the rotation of a matrix without scale to a quaternion
	float Difference(FXMMATRIX matrix, const XMFLOAT4& rotation)
	{
		const XMMATRIX expected = XMMatrixRotationQuaternion(XMLoadFloat4(&rotation));

		float difference = 0.0f;

		for (int i = 0; i < 3; i++)
			difference = std::max(difference, XMVectorGetX(XMVector3Length(XMVectorSubtract(matrix.r[i], expected.r[i]))));

		return difference;
	}

	bool IsTurned(const AnimatorComponent& animator, std::uint32_t joint, const XMFLOAT4& rotation)
	{
		return Difference(Local(animator, joint), rotation) < 1e-4f;
	}

	bool IsBitIdentical(const std::vector<XMMATRIX>& a, const std::vector<XMMATRIX>& b)
	{
		return a.size() == b.size() && memcmp(a.data(), b.data(), a.size() * sizeof(XMMATRIX)) == 0;
	}

	// what an animator without layers and overrides did before there were any
	std::vector<XMMATRIX> EvaluateClips(const AnimatorComponent& animator)
	{
		const AnimationSet& set = *animator.GetAnimations();

		AnimationPose pose, sample;
		float totalWeight = 0.0f;

		for (const AnimatorComponent::PlayingClip& playing : animator.GetPlayingClips())
		{
			if (playing.weight <= 0.0f)
				continue;

			if (totalWeight == 0.0f)
			{
				pose.Sample(set.skeleton, set.clips[playing.clip], playing.time);
				totalWeight = playing.weight;
			}
			else
			{
				sample.Sample(set.skeleton, set.clips[playing.clip], playing.time);
				totalWeight += playing.weight;
				pose.Blend(sample, playing.weight / totalWeight);
			}
		}

		if (totalWeight == 0.0f)
			pose.SetBindPose(set.skeleton);

		std::vector<XMMATRIX> matrices;
		pose.CalculateModelMatrices(set.skeleton, matrices);

		return matrices;
	}

	// angle between the y axis of a joint and a direction, both in the space of the entity
	float AngleOfY(const AnimatorComponent& animator, std::uint32_t joint, const XMFLOAT3& direction)
	{
		return XMVectorGetX(XMVector3AngleBetweenVectors(animator.GetModelMatrices().at(joint).r[1], XMLoadFloat3(&direction)));
	}
}

TEST_SUITE("Animation")
{
	TEST_CASE("Bone masks hold branches, single joints and a soft start")
	{
		const std::shared_ptr<const AnimationSet> set = CreateBody();
		const Skeleton& skeleton = set->skeleton;

		BoneMask mask(skeleton);
		mask.Include(skeleton, "spine");
		CHECK(mask.GetWeights() == std::vector<float>{ 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f });

		mask.Exclude(skeleton, "arm");
		CHECK(mask.GetWeights() == std::vector<float>{ 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f });

		mask.SetJoint(skeleton, "foot", 0.25f);
		mask.SetJoint(skeleton, "hand", 2.0f);
		CHECK(mask.GetWeights() == std::vector<float>{ 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.25f });

		BoneMask soft(skeleton);
		soft.Include(skeleton, "spine", 1.0f, 2);
		CHECK(soft.GetWeights()[spine] == doctest::Approx(1.0f / 3.0f));
		CHECK(soft.GetWeights()[arm] == doctest::Approx(2.0f / 3.0f));
		CHECK(soft.GetWeights()[otherArm] == doctest::Approx(2.0f / 3.0f));
		CHECK(soft.GetWeights()[hand] == 1.0f);
		CHECK(soft.GetWeights()[hips] == 0.0f);
		CHECK(soft.GetWeights()[leg] == 0.0f);

		CHECK_THROWS(soft.Include(skeleton, "tail"));
		CHECK_THROWS(BoneMask().Include(skeleton, "spine"));
		CHECK(BoneMask().IsEmpty());

		AnimatorComponent animator(set);
		CHECK_THROWS(animator.AddLayer("wrong", BoneMask(Skeleton(std::vector<Joint>(1)))));
		CHECK_THROWS(animator.PlayOnLayer(0, wave));
	}

	TEST_CASE("An override layer only touches the joints of its mask")
	{
		const std::shared_ptr<const AnimationSet> set = CreateBody();

		BoneMask mask(set->skeleton);
		mask.Include(set->skeleton, "arm");

		AnimatorComponent animator(set);
		animator.Play(walk);
		const std::size_t layer = animator.AddLayer("wave", mask);
		animator.Update(0.25f);

		const std::vector<XMMATRIX> before = animator.GetModelMatrices();

		animator.PlayOnLayer(layer, wave);
		animator.Update(0.25f);

		// legs walk on while one arm waves and the other one keeps swinging
		CHECK(IsTurned(animator, leg, AroundX(0.6f)));
		CHECK(IsTurned(animator, arm, AroundZ(1.25f)));
		CHECK(IsTurned(animator, hand, AroundZ(0.5f)));
		CHECK(IsTurned(animator, otherArm, AroundX(0.4f)));
		CHECK(memcmp(&before[otherArm], &animator.GetModelMatrices()[otherArm], sizeof(XMMATRIX)) == 0);
		CHECK(memcmp(&before[spine], &animator.GetModelMatrices()[spine], sizeof(XMMATRIX)) == 0);

		animator.SetLayerWeight(layer, 0.5f);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, hand, AroundZ(0.25f)));

		// without a mask the whole body is replaced, also with the bind pose of joints which the clip leaves alone
		animator.SetLayerWeight(layer, 1.0f);
		animator.SetLayerMask(layer, {});
		animator.Update(0.0f);
		CHECK(IsTurned(animator, leg, AroundX(0.0f)));
		CHECK(IsTurned(animator, arm, AroundZ(1.25f)));
	}

	TEST_CASE("An additive layer adds the difference to its reference")
	{
		const std::shared_ptr<const AnimationSet> set = CreateBody();

		AnimatorComponent animator(set);
		animator.Play(walk);
		const std::size_t layer = animator.AddLayer("additive", {}, AnimationLayerMode::Additive);
		animator.Update(0.25f);

		const std::vector<XMMATRIX> before = animator.GetModelMatrices();

		// a clip which does not change differs nowhere from its own first frame
		animator.PlayOnLayer(layer, still);
		animator.Update(0.0f);

		for (std::size_t i = 0; i < before.size(); i++)
			CHECK(Difference(animator.GetModelMatrices()[i] * XMMatrixInverse(nullptr, before[i]), AroundX(0.0f)) < 1e-4f);

		animator.PlayOnLayer(layer, bend);
		animator.Update(0.5f);
		CHECK(IsTurned(animator, spine, AroundX(0.2f)));
		CHECK(IsTurned(animator, leg, AroundX(0.75f)));

		animator.SetLayerWeight(layer, 0.5f);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, spine, AroundX(0.1f)));

		// relative to the bind pose the whole clip is added
		const std::size_t fromBind = animator.AddLayer("bind", {}, AnimationLayerMode::Additive, AdditiveReference::BindPose);
		animator.SetLayerWeight(layer, 0.0f);
		animator.PlayOnLayer(fromBind, still);
		animator.Update(0.0f);
		CHECK(Difference(Local(animator, arm), {}) > 0.1f);

		const XMMATRIX expected = XMMatrixRotationZ(0.5f) * XMMatrixRotationX(0.4f);
		CHECK(XMVectorGetX(XMVector3Length(XMVectorSubtract(Local(animator, arm).r[0], expected.r[0]))) < 1e-4f);
		CHECK(XMVectorGetX(XMVector3Length(XMVectorSubtract(Local(animator, arm).r[1], expected.r[1]))) < 1e-4f);
	}

	TEST_CASE("Layers fade in, out and between clips")
	{
		AnimatorComponent animator(CreateBody());
		const std::size_t layer = animator.AddLayer("layer");
		animator.Update(0.1f);

		animator.PlayOnLayer(layer, still, 1.0f);
		CHECK(animator.GetLayers()[layer].GetWeight() == 0.0f);

		animator.Update(0.5f);
		CHECK(animator.GetLayers()[layer].GetWeight() == doctest::Approx(0.5f));
		CHECK(IsTurned(animator, arm, AroundZ(0.25f)));

		animator.Update(0.6f);
		CHECK(animator.GetLayers()[layer].GetWeight() == 1.0f);

		// asking again every frame does not restart a fade
		for (int i = 0; i < 5; i++)
		{
			animator.SetLayerWeight(layer, 0.0f, 0.5f);
			animator.Update(0.1f);
		}

		CHECK(animator.GetLayers()[layer].GetWeight() == 0.0f);
		CHECK(IsTurned(animator, arm, AroundZ(0.0f)));

		animator.SetLayerWeight(layer, 1.0f);
		animator.PlayOnLayer(layer, wave, 1.0f);
		animator.Update(0.5f);
		CHECK(animator.GetLayers()[layer].playback.GetClips().size() == 2);
		CHECK(animator.GetLayers()[layer].GetWeight() == 1.0f);

		animator.StopLayer(layer, 1.0f);

		for (int i = 0; i < 3; i++)
		{
			animator.Update(0.25f);
			animator.StopLayer(layer, 1.0f);
		}

		CHECK(animator.GetLayers()[layer].GetWeight() == doctest::Approx(0.25f));

		// playing again fades back in from where the layer is
		animator.PlayOnLayer(layer, still, 1.0f);
		animator.Update(0.5f);
		CHECK(animator.GetLayers()[layer].GetWeight() == doctest::Approx(0.625f));

		animator.StopLayer(layer, 0.5f);
		animator.Update(0.6f);
		CHECK(animator.GetLayers()[layer].playback.GetClips().empty());
		CHECK(IsTurned(animator, arm, AroundZ(0.0f)));

		animator.PlayOnLayer(layer, still);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, arm, AroundZ(0.5f)));

		animator.StopLayer(layer);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, arm, AroundZ(0.0f)));
	}

	TEST_CASE("Joint overrides in each space")
	{
		const std::shared_ptr<const AnimationSet> set = CreateBody();

		AnimatorComponent animator(set);
		animator.Play(walk);
		animator.PlayOnLayer(animator.AddLayer("bend", {}, AnimationLayerMode::Additive, AdditiveReference::BindPose), bend);
		animator.Update(0.0f);

		animator.SetJointOverride(arm, AroundZ(1.0f));
		animator.Update(0.0f);
		CHECK(IsTurned(animator, arm, AroundZ(1.0f)));

		// children follow
		const XMMATRIX handOfArm = XMMatrixTranslation(0.0f, 1.0f, 0.0f) * animator.GetModelMatrices()[arm];
		CHECK(XMVectorGetX(XMVector3Length(XMVectorSubtract(animator.GetModelMatrices()[hand].r[3], handOfArm.r[3]))) < 1e-4f);

		// halfway from the animated rotation, around the same axis
		animator.SetJointOverride(leg, AroundX(0.9f), 0.5f);
		animator.SetJointOverride(arm, AroundX(0.5f), 1.0f, JointOverrideSpace::LocalAdditive);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, leg, AroundX(0.6f)));
		CHECK(IsTurned(animator, arm, AroundX(0.9f)));

		// in the space of the entity, whatever the parents do, also overridden ones
		animator.SetJointOverride(spine, AroundZ(0.7f));
		animator.SetJointOverride(hand, AroundY(1.0f), 1.0f, JointOverrideSpace::Model);
		animator.Update(0.0f);
		CHECK(Difference(animator.GetModelMatrices()[hand], AroundY(1.0f)) < 1e-4f);
		CHECK(IsTurned(animator, spine, AroundZ(0.7f)));
		CHECK(IsTurned(animator, arm, AroundX(0.9f)));

		CHECK(animator.GetJointOverrides().size() == 4);
		CHECK(std::ranges::is_sorted(animator.GetJointOverrides(), {}, &JointOverride::joint));

		animator.ClearJointOverride(spine);
		animator.Update(0.0f);
		CHECK(IsTurned(animator, spine, AroundX(0.2f)));

		animator.ClearJointOverrides();
		animator.Update(0.0f);
		CHECK(IsTurned(animator, leg, AroundX(0.3f)));
		CHECK(IsTurned(animator, arm, AroundX(0.4f)));

		CHECK_THROWS(animator.SetJointOverride(100, AroundX(0.0f)));
		CHECK_THROWS(animator.SetJointOverride(arm, { 0.0f, 0.0f, 0.0f, 0.0f }));
	}

	TEST_CASE("Aiming reaches the direction and respects the largest angle")
	{
		AnimatorComponent animator(CreateBody());
		animator.Play(walk);
		animator.Update(0.0f);

		const XMFLOAT3 up = { 0.0f, 1.0f, 0.0f };
		const XMFLOAT3 direction = { 1.0f, 0.0f, 1.0f };

		// the parent is turned too, and the arm has the direction all the same
		animator.SetJointOverride(spine, AroundY(0.8f));
		animator.AimJoint(arm, up, direction);
		animator.Update(0.0f);
		CHECK(AngleOfY(animator, arm, direction) < 1e-3f);

		animator.ClearJointOverride(arm);
		animator.Update(0.0f);
		const float start = AngleOfY(animator, arm, direction);

		animator.AimJoint(arm, up, direction, 0.3f);
		animator.Update(0.0f);
		CHECK(AngleOfY(animator, arm, direction) == doctest::Approx(start - 0.3f).epsilon(0.001));

		animator.AimJoint(arm, up, direction, XM_PI, 0.5f);
		animator.Update(0.0f);
		CHECK(AngleOfY(animator, arm, direction) == doctest::Approx(start * 0.5f).epsilon(0.001));

		const XMFLOAT3 target = { 4.0f, -2.0f, 3.0f };
		animator.AimJointAt(arm, up, target);
		animator.Update(0.0f);

		XMFLOAT3 toTarget;
		XMStoreFloat3(&toTarget, XMVectorSubtract(XMLoadFloat3(&target), animator.GetModelMatrices()[arm].r[3]));
		CHECK(AngleOfY(animator, arm, toTarget) < 1e-3f);

		// straight backwards
		animator.ClearJointOverrides();
		animator.AimJoint(leg, up, { 0.0f, -std::cos(0.3f), -std::sin(0.3f) });
		animator.Update(0.0f);
		CHECK(AngleOfY(animator, leg, { 0.0f, -std::cos(0.3f), -std::sin(0.3f) }) < 1e-3f);
	}

	TEST_CASE("The revision only changes with the pose")
	{
		const std::shared_ptr<const AnimationSet> set = CreateBody();

		BoneMask mask(set->skeleton);
		mask.Include(set->skeleton, "arm");

		AnimatorComponent animator(set);
		const std::size_t layer = animator.AddLayer("layer", mask);
		const std::size_t unseen = animator.AddLayer("unseen");
		animator.PlayOnLayer(layer, wave, 0.0f, false);
		animator.PlayOnLayer(unseen, walk);
		animator.SetLayerWeight(unseen, 0.0f);
		animator.SetJointOverride(spine, AroundZ(0.7f));
		animator.AimJoint(leg, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f });

		animator.Update(2.0f);
		animator.Update(0.1f);
		const std::uint64_t revision = animator.GetPoseRevision();
		CHECK(revision != 0);

		// the clip of the seen layer is at its end, the other one keeps running without weight
		for (int i = 0; i < 3; i++)
		{
			animator.SetLayerWeight(layer, 1.0f);
			animator.SetLayerWeight(layer, 1.0f, 0.5f);
			animator.SetLayerWeight(unseen, 0.0f, 0.5f);
			animator.SetLayerMask(layer, mask);
			animator.SetJointOverride(spine, AroundZ(0.7f));
			animator.SetJointOverride(arm, AroundZ(0.7f), 0.0f);
			animator.AimJoint(leg, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f });
			animator.ClearJointOverride(hand);
			animator.Update(0.1f);
		}

		CHECK(animator.GetPoseRevision() == revision);

		animator.SetJointOverride(spine, AroundZ(0.8f));
		animator.Update(0.1f);
		CHECK(animator.GetPoseRevision() == revision + 1);

		animator.ClearJointOverride(arm);
		animator.Update(0.1f);
		CHECK(animator.GetPoseRevision() == revision + 1);

		animator.SetLayerWeight(unseen, 1.0f, 1.0f);
		animator.Update(0.1f);
		CHECK(animator.GetPoseRevision() == revision + 2);
	}

	TEST_CASE("The base layer gives the same matrices as without layers")
	{
		const std::shared_ptr<const AnimationSet> set = AnimationImporter::LoadAnimationSet("Assets/Models/glTF/Fox/glTF/Fox.gltf", 1.0f);

		AnimatorComponent animator(set);
		AnimatorComponent unused(set);
		unused.AddLayer("never played");
		unused.PlayOnLayer(unused.AddLayer("unseen"), "Run");
		unused.SetLayerWeight(1, 0.0f);
		unused.SetJointOverride(3, AroundX(1.0f), 0.0f);

		const auto check = [&]()
			{
				animator.Update(0.13f);
				unused.Update(0.13f);
				CHECK(IsBitIdentical(animator.GetModelMatrices(), EvaluateClips(animator)));
				CHECK(IsBitIdentical(unused.GetModelMatrices(), animator.GetModelMatrices()));
			};

		for (AnimatorComponent* target : { &animator, &unused })
			target->Play("Survey");

		check();

		for (AnimatorComponent* target : { &animator, &unused })
			target->Play("Walk", 0.5f);

		check();
		check();

		for (AnimatorComponent* target : { &animator, &unused })
			target->Play("Run", 0.5f);

		check();

		for (AnimatorComponent* target : { &animator, &unused })
			target->SetBlend(1, 2, 0.3f);

		check();

		for (AnimatorComponent* target : { &animator, &unused })
			target->Stop();

		check();
	}
}
