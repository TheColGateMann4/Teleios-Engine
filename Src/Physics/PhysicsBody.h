#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsTypes.h"

// body of a PhysicsWorld, destroying it removes it from the world
// when the world is destroyed first, the body is detached: its methods throw, but destroying it is safe
class PhysicsBody
{
public:
	PhysicsBody() = default;
	PhysicsBody(const PhysicsBody&) = delete;
	PhysicsBody& operator=(const PhysicsBody&) = delete;
	virtual ~PhysicsBody() = default;

public:
	virtual PhysicsMotionType GetMotionType() const = 0;
	virtual unsigned int GetLayer() const = 0;
	virtual bool IsTrigger() const = 0;
	virtual void* GetUserData() const = 0;

public: // simulation
	virtual PhysicsPose GetPose() const = 0;
	virtual void SetPose(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) = 0;
	virtual void SetKinematicTarget(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) = 0;

	virtual DirectX::XMFLOAT3 GetLinearVelocity() const = 0;
	virtual void SetLinearVelocity(const DirectX::XMFLOAT3& velocity) = 0;
	virtual DirectX::XMFLOAT3 GetAngularVelocity() const = 0;
	virtual void SetAngularVelocity(const DirectX::XMFLOAT3& velocity) = 0; // radians per second

	// force and impulse are consumed by the next fixed step only
	virtual void AddForce(const DirectX::XMFLOAT3& force) = 0;
	virtual void AddImpulse(const DirectX::XMFLOAT3& impulse) = 0;
};
