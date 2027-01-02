#include "EditorRotation.h"

#include <cmath>

namespace
{
	constexpr float degreesPerRadian = 180.0f / 3.14159265358979323846f;

	// the same angle, turned by whole rounds to be as close as possible
	float Closest(float degrees, float other)
	{
		return degrees + std::round((other - degrees) / 360.0f) * 360.0f;
	}

	DirectX::XMFLOAT3 Closest(DirectX::XMFLOAT3 degrees, DirectX::XMFLOAT3 other)
	{
		return { Closest(degrees.x, other.x), Closest(degrees.y, other.y), Closest(degrees.z, other.z) };
	}

	float GetDistance(DirectX::XMFLOAT3 first, DirectX::XMFLOAT3 second)
	{
		return std::fabs(first.x - second.x) + std::fabs(first.y - second.y) + std::fabs(first.z - second.z);
	}
}

DirectX::XMFLOAT4 EditorRotation::FromDegrees(DirectX::XMFLOAT3 degrees)
{
	DirectX::XMFLOAT4 rotation;
	DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(
		degrees.x / degreesPerRadian, degrees.y / degreesPerRadian, degrees.z / degreesPerRadian));

	return rotation;
}

DirectX::XMFLOAT3 EditorRotation::ToDegrees(DirectX::XMFLOAT4 rotation, DirectX::XMFLOAT3 hint)
{
	DirectX::XMFLOAT4X4 m;
	DirectX::XMStoreFloat4x4(&m, DirectX::XMMatrixRotationQuaternion(DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&rotation))));

	const float cosPitch = std::sqrt(m._31 * m._31 + m._33 * m._33);
	const float pitch = std::atan2(-m._32, cosPitch) * degreesPerRadian;

	// yaw and roll turn around the same axis here, only their sum or difference is known
	if (cosPitch < 0.0005f)
	{
		const float known = std::atan2(-m._13, m._11) * degreesPerRadian;
		const float yaw = -m._32 > 0.0f ? known + hint.z : known - hint.z;

		return Closest({ pitch, yaw, hint.z }, hint);
	}

	const float yaw = std::atan2(m._31, m._33) * degreesPerRadian;
	const float roll = std::atan2(m._12, m._22) * degreesPerRadian;

	const DirectX::XMFLOAT3 first = Closest({ pitch, yaw, roll }, hint);
	const DirectX::XMFLOAT3 second = Closest({ 180.0f - pitch, yaw + 180.0f, roll + 180.0f }, hint);

	return GetDistance(second, hint) < GetDistance(first, hint) ? second : first;
}

bool EditorRotation::IsSame(DirectX::XMFLOAT4 first, DirectX::XMFLOAT4 second)
{
	const float dot = first.x * second.x + first.y * second.y + first.z * second.z + first.w * second.w;

	return std::fabs(dot) > 1.0f - 1.0e-6f;
}

DirectX::XMFLOAT3 EditorRotationMemory::Show(std::uint64_t id, DirectX::XMFLOAT4 rotation)
{
	const auto found = m_degrees.find(id);

	if (found != m_degrees.end() && EditorRotation::IsSame(EditorRotation::FromDegrees(found->second), rotation))
		return found->second;

	const DirectX::XMFLOAT3 degrees = EditorRotation::ToDegrees(rotation, found != m_degrees.end() ? found->second : DirectX::XMFLOAT3{});
	m_degrees[id] = degrees;

	return degrees;
}

DirectX::XMFLOAT4 EditorRotationMemory::Enter(std::uint64_t id, DirectX::XMFLOAT3 degrees)
{
	m_degrees[id] = degrees;

	return EditorRotation::FromDegrees(degrees);
}

void EditorRotationMemory::Clear()
{
	m_degrees.clear();
}
