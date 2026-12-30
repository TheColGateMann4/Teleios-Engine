#pragma once
#include "Skeleton.h"
#include "AnimationClip.h"

// local transforms of all joints of a skeleton
class AnimationPose
{
public:
	void SetBindPose(const Skeleton& skeleton);

	// bind pose with the tracks of the clip applied. Before the first and after the last key their values are held
	void Sample(const Skeleton& skeleton, const AnimationClip& clip, float time);

	// moves this pose towards the other one, 0 keeps this, 1 gives the other. Rotations take the shortest path
	void Blend(const AnimationPose& other, float weight);

	// matrices from joint space to the space of the root (row vectors). No allocation once the vector is large enough
	void CalculateModelMatrices(const Skeleton& skeleton, std::vector<DirectX::XMMATRIX>& matrices) const;

public:
	std::vector<JointTransform> joints;
};
