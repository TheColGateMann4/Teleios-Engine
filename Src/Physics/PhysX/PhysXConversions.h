#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsTypes.h"

#include <physx/PxPhysicsAPI.h>

// internal to the PhysX backend
// the engine is left-handed with Y up, PhysX does not care for these operations so values are passed straight through

namespace PhysXConversions
{
	// these throw on values PhysX can't work with
	physx::PxVec3 ToPx(const DirectX::XMFLOAT3& value);
	physx::PxQuat ToPx(const DirectX::XMFLOAT4& value);
	physx::PxTransform ToPx(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation);

	DirectX::XMFLOAT3 FromPx(const physx::PxVec3& value);
	PhysicsPose FromPx(const physx::PxTransform& value);

	physx::PxVec3 ToDirection(const DirectX::XMFLOAT3& direction);
	float ToDistance(float maxDistance, float limit);

	physx::PxRigidDynamicLockFlags ToPx(const PhysicsAxisLock& value);
	PhysicsAxisLock FromPx(physx::PxRigidDynamicLockFlags value);

	float CheckSize(float size);
	physx::PxBoxGeometry ToBoxGeometry(const DirectX::XMFLOAT3& halfExtents);
}
