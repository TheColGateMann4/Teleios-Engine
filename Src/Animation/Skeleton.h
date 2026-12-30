#pragma once
#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// position, rotation and scale of a joint relative to its parent
struct JointTransform
{
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
};

struct Joint
{
	static constexpr std::uint32_t none = 0xFFFFFFFF;

	std::string name;
	std::uint32_t parent = none;
	JointTransform bindTransform;
};

// joints sorted parents first
class Skeleton
{
public:
	Skeleton() = default;
	explicit Skeleton(std::vector<Joint> joints); // throws if a parent does not come before its child

public:
	const std::vector<Joint>& GetJoints() const;
	std::uint32_t GetJointCount() const;

	// first joint with the name, Joint::none if there is none
	std::uint32_t FindJoint(const std::string& name) const;

private:
	std::vector<Joint> m_joints;
	std::unordered_map<std::string, std::uint32_t> m_jointNames;
};
