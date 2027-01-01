#pragma once
#include "Animation/AnimationPose.h"
#include "Animation/BoneMask.h"
#include "Animation/RagdollDescription.h"
#include "Physics/PhysicsBody.h"
#include "Physics/PhysicsJoint.h"
#include "Physics/PhysicsTypes.h"

#include <memory>
#include <vector>

// on an animator entity which can fall, added with Ragdolls::Add or Ragdolls::Start. Everything is handled by Ragdolls
struct RagdollComponent
{
	enum class State
	{
		Animated,
		Falling, // bodies drive the pose, of the whole character or of a part of it
		GettingUp // from the pose it lay in to the clip
	};

	// one body of the description
	struct Bone
	{
		std::uint32_t joint = 0;
		std::uint32_t description = 0; // index of the body in the description
		int parent = -1; // bone of the nearest joint above with one, otherwise the first bone
		bool followsJoint = false; // there is a joint with a body above it, so its position follows from the skeleton
		DirectX::XMFLOAT3 position = {}; // of the body in the frame of the joint, in world units
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };

		std::unique_ptr<PhysicsBody> body; // null while animated, and for bones outside of the falling part
		bool isAnchor = false; // kinematic, follows the animation and holds the falling part

		// world poses of the body: of the last two fixed steps while falling, of the last two frames while animated
		PhysicsPose previousPose;
		PhysicsPose currentPose;

		Bone() = default;
		Bone(const Bone&) = delete;
		Bone& operator=(const Bone&) = delete;
		Bone(Bone&&) noexcept = default;
		Bone& operator=(Bone&&) noexcept = default;
	};

	RagdollComponent() = default;
	// move only, since it owns bodies. Said here, so that nothing takes it for copyable
	RagdollComponent(const RagdollComponent&) = delete;
	RagdollComponent& operator=(const RagdollComponent&) = delete;
	RagdollComponent(RagdollComponent&&) noexcept = default;
	RagdollComponent& operator=(RagdollComponent&&) noexcept = default;

	std::shared_ptr<const RagdollDescription> description;

	// runtime data
	State state = State::Animated;
	std::vector<Bone> bones;
	std::vector<std::unique_ptr<PhysicsJoint>> joints; // destroyed before the bodies
	AnimationPose startPose; // local transforms when it started to fall
	std::vector<JointTransform> pose; // given to the animator
	std::vector<DirectX::XMFLOAT3> modelScales; // of the joints when it started to fall
	BoneMask mask; // of the falling part, empty for the whole character
	DirectX::XMFLOAT4X4 appliedWorld = {}; // of the entity
	float entityScale = 1.0f;
	float recordedTime = 0.0f; // between the two recorded poses, 0 without two
	bool hasRecord = false;
	bool isApplied = false; // the sleeping bodies are in the pose of the animator
	float blendTime = 0.0f; // of getting up
	float blendElapsed = 0.0f;
};
