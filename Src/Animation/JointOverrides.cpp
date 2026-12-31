#include "JointOverrides.h"

#include "Includes/CppIncludes.h"

#include <algorithm>

using DirectX::CXMMATRIX;
using DirectX::FXMMATRIX;
using DirectX::XMMATRIX;
using DirectX::XMVECTOR;

namespace
{
	XMVECTOR GetRotation(FXMMATRIX matrix)
	{
		XMVECTOR scale, rotation, position;

		// fails for a scale of zero
		return DirectX::XMMatrixDecompose(&scale, &rotation, &position, matrix) ? rotation : DirectX::XMQuaternionIdentity();
	}

	// turns the rotation of the joint so that its axis points along the direction, both in the space of the parent
	XMVECTOR Aim(const JointTransform& joint, const JointOverride& target, FXMMATRIX parent, CXMMATRIX model)
	{
		const XMVECTOR rotation = DirectX::XMLoadFloat4(&joint.rotation);
		XMVECTOR direction = DirectX::XMLoadFloat3(&target.aim);

		if (target.type == JointOverrideType::AimTarget)
			direction = DirectX::XMVectorSubtract(direction, model.r[3]);

		XMVECTOR determinant;
		const XMMATRIX toParent = DirectX::XMMatrixInverse(&determinant, parent);

		if (DirectX::XMVectorGetX(determinant) == 0.0f)
			return rotation;

		direction = DirectX::XMVector3TransformNormal(direction, toParent);

		const XMVECTOR axis = DirectX::XMVectorMultiply(DirectX::XMLoadFloat3(&target.axis), DirectX::XMLoadFloat3(&joint.scale));
		const XMVECTOR current = DirectX::XMVector3Rotate(axis, rotation);

		if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(direction)) == 0.0f || DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(current)) == 0.0f)
			return rotation;

		const XMVECTOR from = DirectX::XMVector3Normalize(current);
		const XMVECTOR to = DirectX::XMVector3Normalize(direction);

		XMVECTOR around = DirectX::XMVector3Cross(from, to);
		const float sine = DirectX::XMVectorGetX(DirectX::XMVector3Length(around));
		const float angle = std::atan2(sine, DirectX::XMVectorGetX(DirectX::XMVector3Dot(from, to)));

		// opposite directions can be turned around any axis at a right angle
		if (sine < 1e-6f)
			around = DirectX::XMVector3Orthogonal(from);

		const float turn = std::min(angle, target.maxAngle) * target.weight;

		return DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(rotation, DirectX::XMQuaternionRotationAxis(around, turn)));
	}
}

bool JointOverride::IsSame(const JointOverride& other) const
{
	return joint == other.joint && type == other.type && space == other.space && maxAngle == other.maxAngle && weight == other.weight &&
		memcmp(&rotation, &other.rotation, sizeof(rotation)) == 0 && memcmp(&axis, &other.axis, sizeof(axis)) == 0 &&
		memcmp(&aim, &other.aim, sizeof(aim)) == 0;
}

void JointOverrides::Apply(const Skeleton& skeleton, const std::vector<JointOverride>& overrides, AnimationPose& pose, std::vector<XMMATRIX>& matrices)
{
	// the matrices from here on are outdated
	std::uint32_t outdated = Joint::none;

	for (const JointOverride& change : overrides)
	{
		if (change.weight <= 0.0f)
			continue;

		if (outdated != Joint::none)
			pose.CalculateModelMatrices(skeleton, matrices, outdated);

		const std::uint32_t parentJoint = skeleton.GetJoints()[change.joint].parent;
		const XMMATRIX parent = parentJoint == Joint::none ? DirectX::XMMatrixIdentity() : matrices[parentJoint];

		JointTransform& joint = pose.joints[change.joint];
		const XMVECTOR current = DirectX::XMLoadFloat4(&joint.rotation);
		XMVECTOR result;

		if (change.type != JointOverrideType::Rotation)
			result = Aim(joint, change, parent, matrices[change.joint]);
		else
		{
			const XMVECTOR rotation = DirectX::XMLoadFloat4(&change.rotation);

			if (change.space == JointOverrideSpace::LocalAdditive)
				result = DirectX::XMQuaternionMultiply(DirectX::XMQuaternionSlerp(DirectX::XMQuaternionIdentity(), rotation, change.weight), current);
			else if (change.space == JointOverrideSpace::Local)
				result = DirectX::XMQuaternionSlerp(current, rotation, change.weight);
			else
				result = DirectX::XMQuaternionSlerp(current, DirectX::XMQuaternionMultiply(rotation, DirectX::XMQuaternionInverse(GetRotation(parent))), change.weight);
		}

		DirectX::XMStoreFloat4(&joint.rotation, DirectX::XMQuaternionNormalize(result));
		outdated = change.joint;
	}

	if (outdated != Joint::none)
		pose.CalculateModelMatrices(skeleton, matrices, outdated);
}
