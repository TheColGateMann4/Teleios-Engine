#pragma once
#include "AnimationPose.h"

enum class JointOverrideSpace
{
	Local, // replaces the rotation relative to the parent
	LocalAdditive, // turns the joint further, around its own axes
	Model // replaces the rotation in the space of the entity
};

enum class JointOverrideType
{
	Rotation,
	AimDirection, // turns the joint so that an axis of it points in a direction
	AimTarget // the same towards a point
};

// change of one joint from code, applied after the clips
struct JointOverride
{
	std::uint32_t joint = 0;
	JointOverrideType type = JointOverrideType::Rotation;
	JointOverrideSpace space = JointOverrideSpace::Local;
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 axis = { 0.0f, 0.0f, 1.0f }; // of the joint, which points forward
	DirectX::XMFLOAT3 aim = { 0.0f, 0.0f, 1.0f }; // direction or target in the space of the entity
	float maxAngle = DirectX::XM_PI; // largest turn from the animated pose
	float weight = 1.0f;

	bool IsSame(const JointOverride& other) const;
};

namespace JointOverrides
{
	// overrides have to be sorted by joint, one for each. matrices are those of the pose and are updated,
	// parents first, so that children follow
	void Apply(const Skeleton& skeleton, const std::vector<JointOverride>& overrides, AnimationPose& pose, std::vector<DirectX::XMMATRIX>& matrices);
}
