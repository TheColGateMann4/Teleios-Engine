#pragma once
#include "Skeleton.h"
#include "AnimationClip.h"

#include <span>

// local transforms of all joints of a skeleton
class AnimationPose
{
public:
	void SetBindPose(const Skeleton& skeleton);

	// bind pose with the tracks of the clip applied. Before the first and after the last key their values are held
	void Sample(const Skeleton& skeleton, const AnimationClip& clip, float time);

	// moves this pose towards the other one, 0 keeps this, 1 gives the other. Rotations take the shortest path
	void Blend(const AnimationPose& other, float weight);

	// Blend with the weight of each joint multiplied by mask. An empty mask is 1 for all joints
	void BlendMasked(const AnimationPose& other, float weight, std::span<const float> mask);

	// adds the difference from reference to pose: positions are added, rotations turn the joint further around its own axes
	// and scales are multiplied
	void AddDifference(const AnimationPose& pose, const AnimationPose& reference, float weight, std::span<const float> mask);

	// matrices from joint space to the space of the root (row vectors). No allocation once the vector is large enough.
	// Joints before first keep their matrices
	void CalculateModelMatrices(const Skeleton& skeleton, std::vector<DirectX::XMMATRIX>& matrices, std::uint32_t first = 0) const;

public:
	std::vector<JointTransform> joints;
};
