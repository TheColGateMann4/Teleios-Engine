#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsTypes.h"
#include "System/GridChanges.h"

class PhysicsHeightFieldShape;
class PhysicsJoint;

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

	// see PhysicsBodyDescription::reportsContacts. Touches which there are already are reported by the next step, those
	// with sleeping bodies maybe only when they wake
	virtual void SetReportsContacts(bool reportsContacts) = 0;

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

	// position is in world space
	virtual void AddForceAtPosition(const DirectX::XMFLOAT3& force, const DirectX::XMFLOAT3& position) = 0;
	virtual void AddImpulseAtPosition(const DirectX::XMFLOAT3& impulse, const DirectX::XMFLOAT3& position) = 0;

	virtual void AddTorque(const DirectX::XMFLOAT3& torque) = 0;
	virtual void AddAngularImpulse(const DirectX::XMFLOAT3& impulse) = 0;

	// velocity of a point which moves with the body, position is in world space
	virtual DirectX::XMFLOAT3 GetVelocityAtPosition(const DirectX::XMFLOAT3& position) const = 0;

	// always true for a static body
	virtual bool IsSleeping() const = 0;
	virtual void WakeUp() = 0;

	// dynamic bodies only, others ignore it. Velocities become zero. PhysX wakes a sleeping body when what it rests on goes
	// away only if it has found their touch in a step, so a body which slept when it was saved needs RestoreSleep
	virtual void PutToSleep() = 0;

	// for a dynamic body which slept when it was saved, others ignore it. IsSleeping is true at once, but the body is
	// awake for the next step, so that what it touches is found and it wakes when that goes away. After that step it is
	// asleep at the pose it has now, unless something woke it or it moved as fast as one which nothing holds. Until then a
	// body near it which is destroyed or moved with SetPose wakes it. One which has too little to stand on, such as a crate
	// more than half over an edge, starts to tip too slowly to be told from a resting stack: if that is saved as sleeping
	// (a support moved with SetPose under a body which was asleep already), it sleeps until something touches or wakes it
	virtual void RestoreSleep() = 0;

public: // joints
	// of those which are attached to this body, as either of their two
	virtual std::size_t GetJointCount() const = 0;
	virtual PhysicsJoint& GetJoint(std::size_t index) const = 0; // in no particular order

public: // height fields
	// the body has to have one height field and nothing else, whose surface becomes that of 'shape', which needs the same
	// samples, size and heights. 'changed' is the part in samples which differs, bodies which rest near it are woken
	virtual void UpdateHeightField(const PhysicsHeightFieldShape& shape, const GridRect& changed) = 0;

public: // properties of dynamic and kinematic bodies, for static ones the getters return zero or false and the setters throw
	virtual float GetMass() const = 0;
	virtual void SetMass(float mass) = 0; // inertia follows

	// local
	virtual DirectX::XMFLOAT3 GetCenterOfMass() const = 0;
	virtual void SetCenterOfMass(const DirectX::XMFLOAT3& centerOfMass) = 0;

	virtual float GetLinearDamping() const = 0;
	virtual void SetLinearDamping(float damping) = 0;
	virtual float GetAngularDamping() const = 0;
	virtual void SetAngularDamping(float damping) = 0;

	virtual PhysicsAxisLock GetLockedAxes() const = 0;
	virtual void SetLockedAxes(const PhysicsAxisLock& lockedAxes) = 0;

	virtual bool GetGravityEnabled() const = 0;
	virtual void SetGravityEnabled(bool enabled) = 0;
};
