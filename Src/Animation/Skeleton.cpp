#include "Skeleton.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

Skeleton::Skeleton(std::vector<Joint> joints)
	:
	m_joints(std::move(joints))
{
	for (std::uint32_t i = 0; i < m_joints.size(); i++)
	{
		THROW_INTERNAL_ERROR_IF("Parent of a joint has to come before it", m_joints[i].parent != Joint::none && m_joints[i].parent >= i);

		m_jointNames.try_emplace(m_joints[i].name, i);
	}
}

const std::vector<Joint>& Skeleton::GetJoints() const
{
	return m_joints;
}

std::uint32_t Skeleton::GetJointCount() const
{
	return static_cast<std::uint32_t>(m_joints.size());
}

std::uint32_t Skeleton::FindJoint(const std::string& name) const
{
	const auto found = m_jointNames.find(name);

	return found == m_jointNames.end() ? Joint::none : found->second;
}
