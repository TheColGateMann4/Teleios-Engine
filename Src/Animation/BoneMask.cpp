#include "BoneMask.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

BoneMask::BoneMask(const Skeleton& skeleton, float weight)
	:
	m_weights(skeleton.GetJointCount(), std::clamp(weight, 0.0f, 1.0f))
{

}

BoneMask::BoneMask(std::vector<float> weights)
	:
	m_weights(std::move(weights))
{
	for (float& weight : m_weights)
		weight = std::clamp(weight, 0.0f, 1.0f);
}

void BoneMask::Include(const Skeleton& skeleton, const std::string& joint, float weight, std::uint32_t softJoints)
{
	const std::uint32_t first = FindJoint(skeleton, joint);

	weight = std::clamp(weight, 0.0f, 1.0f);

	// depth below the first joint, parents come before their children
	std::vector<std::uint32_t> depths(m_weights.size(), Joint::none);

	for (std::uint32_t i = first; i < m_weights.size(); i++)
	{
		const std::uint32_t parent = skeleton.GetJoints()[i].parent;

		if (i == first)
			depths[i] = 0;
		else if (parent != Joint::none && depths[parent] != Joint::none)
			depths[i] = depths[parent] + 1;
		else
			continue;

		m_weights[i] = depths[i] < softJoints ? weight * static_cast<float>(depths[i] + 1) / static_cast<float>(softJoints + 1) : weight;
	}
}

void BoneMask::Exclude(const Skeleton& skeleton, const std::string& joint)
{
	Include(skeleton, joint, 0.0f);
}

void BoneMask::SetJoint(const Skeleton& skeleton, const std::string& joint, float weight)
{
	m_weights[FindJoint(skeleton, joint)] = std::clamp(weight, 0.0f, 1.0f);
}

bool BoneMask::IsEmpty() const
{
	return m_weights.empty();
}

const std::vector<float>& BoneMask::GetWeights() const
{
	return m_weights;
}

std::uint32_t BoneMask::FindJoint(const Skeleton& skeleton, const std::string& joint) const
{
	THROW_INTERNAL_ERROR_IF("Bone mask was not created for this skeleton", m_weights.size() != skeleton.GetJointCount());

	const std::uint32_t index = skeleton.FindJoint(joint);

	THROW_INTERNAL_ERROR_IF(("There is no joint \"" + joint + "\"").c_str(), index == Joint::none);

	return index;
}
