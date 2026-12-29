#include "PhysXConversions.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	bool IsFinite(const DirectX::XMFLOAT3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}
}

namespace PhysXConversions
{
	physx::PxVec3 ToPx(const DirectX::XMFLOAT3& value)
	{
		THROW_INTERNAL_ERROR_IF("Vector given to physics is not finite", !IsFinite(value));

		return physx::PxVec3(value.x, value.y, value.z);
	}

	physx::PxQuat ToPx(const DirectX::XMFLOAT4& value)
	{
		physx::PxQuat result(value.x, value.y, value.z, value.w);

		const float length = result.magnitude();

		THROW_INTERNAL_ERROR_IF("Quaternion given to physics is not valid", !std::isfinite(length) || length <= 0.0f);

		return result * (1.0f / length);
	}

	physx::PxTransform ToPx(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
	{
		return physx::PxTransform(ToPx(position), ToPx(rotation));
	}

	DirectX::XMFLOAT3 FromPx(const physx::PxVec3& value)
	{
		return { value.x, value.y, value.z };
	}

	PhysicsPose FromPx(const physx::PxTransform& value)
	{
		return { FromPx(value.p), { value.q.x, value.q.y, value.q.z, value.q.w } };
	}

	physx::PxVec3 ToDirection(const DirectX::XMFLOAT3& direction)
	{
		physx::PxVec3 result = ToPx(direction);

		THROW_INTERNAL_ERROR_IF("Direction of physics query can't be zero", result.normalize() <= 0.0f);

		return result;
	}

	float ToDistance(float maxDistance, float limit)
	{
		THROW_INTERNAL_ERROR_IF("Distance of physics query has to be zero or positive", !(maxDistance >= 0.0f));

		return std::min(maxDistance, limit);
	}

	float CheckSize(float size)
	{
		THROW_INTERNAL_ERROR_IF("Size of physics shape has to be positive", !(size > 0.0f) || !std::isfinite(size));

		return size;
	}

	physx::PxBoxGeometry ToBoxGeometry(const DirectX::XMFLOAT3& halfExtents)
	{
		return physx::PxBoxGeometry(CheckSize(halfExtents.x), CheckSize(halfExtents.y), CheckSize(halfExtents.z));
	}
}
