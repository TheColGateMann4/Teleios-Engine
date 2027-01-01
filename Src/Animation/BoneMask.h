#pragma once
#include "Skeleton.h"

// a weight from 0 to 1 for each joint of a skeleton, for animation layers. An empty mask stands for all joints
class BoneMask
{
public:
	BoneMask() = default;
	explicit BoneMask(const Skeleton& skeleton, float weight = 0.0f);
	// one weight for each joint, none for all joints
	explicit BoneMask(std::vector<float> weights);

public:
	// sets the joint and all its children. With softJoints the weight rises over that many joints from the given one down,
	// so it reaches the full weight at depth softJoints
	void Include(const Skeleton& skeleton, const std::string& joint, float weight = 1.0f, std::uint32_t softJoints = 0);

	// sets the joint and all its children to 0
	void Exclude(const Skeleton& skeleton, const std::string& joint);

	// only this joint
	void SetJoint(const Skeleton& skeleton, const std::string& joint, float weight);

public:
	bool IsEmpty() const;

	// one for each joint, none if the mask is empty
	const std::vector<float>& GetWeights() const;

	bool operator==(const BoneMask&) const = default;

private:
	std::uint32_t FindJoint(const Skeleton& skeleton, const std::string& joint) const;

private:
	std::vector<float> m_weights;
};
