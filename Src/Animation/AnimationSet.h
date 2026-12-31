#pragma once
#include "Skeleton.h"
#include "AnimationClip.h"

// skeleton and clips of one file at one scale. Constant once loaded, shared by all animators
struct AnimationSet
{
	static constexpr std::uint32_t noClip = 0xFFFFFFFF;

	// first clip with the name, noClip if there is none
	std::uint32_t FindClip(const std::string& name) const
	{
		for (std::uint32_t i = 0; i < clips.size(); i++)
			if (clips[i].name == name)
				return i;

		return noClip;
	}

	Skeleton skeleton;
	std::vector<AnimationClip> clips;
	float scale = 1.0f; // uniform import scale, already applied
};

// the set at another import scale, which applies to positions. Rotations and scales of joints stay
inline AnimationSet ScaleAnimationSet(const AnimationSet& source, float scale)
{
	const auto scalePosition = [scale](DirectX::XMFLOAT3& position)
		{
			position = { position.x * scale, position.y * scale, position.z * scale };
		};

	std::vector<Joint> joints = source.skeleton.GetJoints();

	for (Joint& joint : joints)
		scalePosition(joint.bindTransform.position);

	AnimationSet result;
	result.skeleton = Skeleton(std::move(joints));
	result.clips = source.clips;
	result.scale = source.scale * scale;

	for (AnimationClip& clip : result.clips)
		for (JointTrack& track : clip.tracks)
			for (std::vector<DirectX::XMFLOAT3>* positions : { &track.positions.values, &track.positions.inTangents, &track.positions.outTangents })
				for (DirectX::XMFLOAT3& position : *positions)
					scalePosition(position);

	return result;
}
