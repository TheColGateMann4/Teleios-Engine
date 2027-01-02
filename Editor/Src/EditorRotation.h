#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include <unordered_map>

// rotations as an inspector shows them: pitch (x), yaw (y) and roll (z) in degrees, as XMQuaternionRotationRollPitchYaw
// takes them. A quaternion has many such triples, and near 90 degrees of pitch a small change of it gives other ones
namespace EditorRotation
{
	DirectX::XMFLOAT4 FromDegrees(DirectX::XMFLOAT3 degrees);

	// the triple of the quaternion which is closest to 'hint'
	DirectX::XMFLOAT3 ToDegrees(DirectX::XMFLOAT4 rotation, DirectX::XMFLOAT3 hint = {});

	// also if one is the negative of the other
	bool IsSame(DirectX::XMFLOAT4 first, DirectX::XMFLOAT4 second);
}

// keeps what was typed, so that it doesn't turn into another triple of the same rotation while it is edited
class EditorRotationMemory
{
public:
	DirectX::XMFLOAT3 Show(std::uint64_t id, DirectX::XMFLOAT4 rotation);

	// returns the rotation to set
	DirectX::XMFLOAT4 Enter(std::uint64_t id, DirectX::XMFLOAT3 degrees);

	void Clear();

private:
	std::unordered_map<std::uint64_t, DirectX::XMFLOAT3> m_degrees;
};
