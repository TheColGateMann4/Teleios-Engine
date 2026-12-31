#include "AnimationPose.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	DirectX::XMVECTOR Load(const DirectX::XMFLOAT3& value)
	{
		return DirectX::XMLoadFloat3(&value);
	}

	DirectX::XMVECTOR Load(const DirectX::XMFLOAT4& value)
	{
		return DirectX::XMLoadFloat4(&value);
	}

	void Store(DirectX::XMFLOAT3& target, DirectX::XMVECTOR value)
	{
		DirectX::XMStoreFloat3(&target, value);
	}

	void Store(DirectX::XMFLOAT4& target, DirectX::XMVECTOR value)
	{
		DirectX::XMStoreFloat4(&target, value);
	}

	// leaves the result as it is without keys
	template<class T>
	void SampleKeys(const AnimationKeys<T>& keys, float time, T& result)
	{
		constexpr bool isRotation = std::is_same_v<T, DirectX::XMFLOAT4>;

		if (keys.times.empty())
			return;

		const auto next = std::upper_bound(keys.times.begin(), keys.times.end(), time);

		if (next == keys.times.begin())
		{
			result = keys.values.front();
			return;
		}

		if (next == keys.times.end())
		{
			result = keys.values.back();
			return;
		}

		const size_t second = static_cast<size_t>(next - keys.times.begin());
		const size_t first = second - 1;

		if (keys.interpolation == AnimationInterpolation::Step)
		{
			result = keys.values[first];
			return;
		}

		const float length = keys.times[second] - keys.times[first];
		const float s = length > 0.0f ? (time - keys.times[first]) / length : 0.0f;

		DirectX::XMVECTOR value;

		if (keys.interpolation == AnimationInterpolation::Linear)
		{
			if constexpr (isRotation)
				value = DirectX::XMQuaternionSlerp(Load(keys.values[first]), Load(keys.values[second]), s);
			else
				value = DirectX::XMVectorLerp(Load(keys.values[first]), Load(keys.values[second]), s);
		}
		else
		{
			const float s2 = s * s;
			const float s3 = s2 * s;

			value = DirectX::XMVectorScale(Load(keys.values[first]), 2.0f * s3 - 3.0f * s2 + 1.0f);
			value = DirectX::XMVectorAdd(value, DirectX::XMVectorScale(Load(keys.outTangents[first]), (s3 - 2.0f * s2 + s) * length));
			value = DirectX::XMVectorAdd(value, DirectX::XMVectorScale(Load(keys.values[second]), -2.0f * s3 + 3.0f * s2));
			value = DirectX::XMVectorAdd(value, DirectX::XMVectorScale(Load(keys.inTangents[second]), (s3 - s2) * length));
		}

		if constexpr (isRotation)
			value = DirectX::XMQuaternionNormalize(value);

		Store(result, value);
	}

	void BlendJoint(JointTransform& joint, const JointTransform& target, float weight)
	{
		Store(joint.position, DirectX::XMVectorLerp(Load(joint.position), Load(target.position), weight));
		Store(joint.scale, DirectX::XMVectorLerp(Load(joint.scale), Load(target.scale), weight));

		const DirectX::XMVECTOR rotation = Load(joint.rotation);
		DirectX::XMVECTOR targetRotation = Load(target.rotation);

		if (DirectX::XMVectorGetX(DirectX::XMQuaternionDot(rotation, targetRotation)) < 0.0f)
			targetRotation = DirectX::XMVectorNegate(targetRotation);

		Store(joint.rotation, DirectX::XMQuaternionNormalize(DirectX::XMVectorLerp(rotation, targetRotation, weight)));
	}
}

void AnimationPose::SetBindPose(const Skeleton& skeleton)
{
	joints.resize(skeleton.GetJointCount());

	for (std::uint32_t i = 0; i < skeleton.GetJointCount(); i++)
		joints[i] = skeleton.GetJoints()[i].bindTransform;
}

void AnimationPose::Sample(const Skeleton& skeleton, const AnimationClip& clip, float time)
{
	SetBindPose(skeleton);

	for (const JointTrack& track : clip.tracks)
	{
		THROW_INTERNAL_ERROR_IF("Animation clip does not fit the skeleton", track.joint >= joints.size());

		JointTransform& joint = joints[track.joint];

		SampleKeys(track.positions, time, joint.position);
		SampleKeys(track.rotations, time, joint.rotation);
		SampleKeys(track.scales, time, joint.scale);
	}
}

void AnimationPose::Blend(const AnimationPose& other, float weight)
{
	THROW_INTERNAL_ERROR_IF("Tried to blend poses of different skeletons", other.joints.size() != joints.size());

	for (size_t i = 0; i < joints.size(); i++)
		BlendJoint(joints[i], other.joints[i], weight);
}

void AnimationPose::BlendMasked(const AnimationPose& other, float weight, std::span<const float> mask)
{
	THROW_INTERNAL_ERROR_IF("Tried to blend poses of different skeletons", other.joints.size() != joints.size());
	THROW_INTERNAL_ERROR_IF("Mask does not fit the pose", !mask.empty() && mask.size() != joints.size());

	for (size_t i = 0; i < joints.size(); i++)
	{
		const float jointWeight = mask.empty() ? weight : weight * mask[i];

		// joints outside of the mask stay bit identical
		if (jointWeight > 0.0f)
			BlendJoint(joints[i], other.joints[i], jointWeight);
	}
}

void AnimationPose::AddDifference(const AnimationPose& pose, const AnimationPose& reference, float weight, std::span<const float> mask)
{
	THROW_INTERNAL_ERROR_IF("Tried to add poses of different skeletons", pose.joints.size() != joints.size() || reference.joints.size() != joints.size());
	THROW_INTERNAL_ERROR_IF("Mask does not fit the pose", !mask.empty() && mask.size() != joints.size());

	for (size_t i = 0; i < joints.size(); i++)
	{
		const float jointWeight = mask.empty() ? weight : weight * mask[i];

		if (jointWeight <= 0.0f)
			continue;

		JointTransform& joint = joints[i];
		const JointTransform& source = pose.joints[i];
		const JointTransform& base = reference.joints[i];

		const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(Load(source.position), Load(base.position));
		Store(joint.position, DirectX::XMVectorAdd(Load(joint.position), DirectX::XMVectorScale(offset, jointWeight)));

		const auto scale = [jointWeight](float value, float from, float to)
			{
				return from == 0.0f ? value : value * (1.0f + (to / from - 1.0f) * jointWeight);
			};

		joint.scale = { scale(joint.scale.x, base.scale.x, source.scale.x), scale(joint.scale.y, base.scale.y, source.scale.y),
			scale(joint.scale.z, base.scale.z, source.scale.z) };

		const DirectX::XMVECTOR difference = DirectX::XMQuaternionMultiply(Load(source.rotation), DirectX::XMQuaternionInverse(Load(base.rotation)));
		const DirectX::XMVECTOR part = DirectX::XMQuaternionSlerp(DirectX::XMQuaternionIdentity(), difference, jointWeight);

		Store(joint.rotation, DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(part, Load(joint.rotation))));
	}
}

void AnimationPose::CalculateModelMatrices(const Skeleton& skeleton, std::vector<DirectX::XMMATRIX>& matrices, std::uint32_t first) const
{
	THROW_INTERNAL_ERROR_IF("Pose does not fit the skeleton", joints.size() != skeleton.GetJointCount());

	matrices.resize(joints.size());

	for (size_t i = first; i < joints.size(); i++)
	{
		const JointTransform& joint = joints[i];

		DirectX::XMMATRIX matrix = DirectX::XMMatrixScaling(joint.scale.x, joint.scale.y, joint.scale.z) *
			DirectX::XMMatrixRotationQuaternion(Load(joint.rotation));
		matrix.r[3] = DirectX::XMVectorSet(joint.position.x, joint.position.y, joint.position.z, 1.0f);

		const std::uint32_t parent = skeleton.GetJoints()[i].parent;

		matrices[i] = parent == Joint::none ? matrix : matrix * matrices[parent];
	}
}
