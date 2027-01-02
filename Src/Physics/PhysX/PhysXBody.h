#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsBody.h"

#include <physx/PxPhysicsAPI.h>

class PhysXEvents;
class PhysXFoundation;
class PhysXGeometry;
class PhysXJoint;

// internal to the PhysX backend
class PhysXBody : public PhysicsBody
{
public:
	// bodies which have to sleep again after the next step, by id
	using RestingBodies = std::map<std::uint64_t, PhysXBody*>;

	// takes ownership of the actor, whose userData is pointed at this object
	// id tells the order in which the bodies of a world were created
	PhysXBody(std::shared_ptr<PhysXFoundation> foundation, std::shared_ptr<const PhysXGeometry> geometry, PhysXEvents& events, RestingBodies& restingBodies, std::uint64_t id, physx::PxRigidActor* pActor, const PhysicsBodyDescription& description);
	virtual ~PhysXBody() override;

public:
	virtual PhysicsMotionType GetMotionType() const override;
	virtual unsigned int GetLayer() const override;
	virtual bool IsTrigger() const override;
	virtual void* GetUserData() const override;
	virtual void SetReportsContacts(bool reportsContacts) override;

public: // simulation
	virtual PhysicsPose GetPose() const override;
	virtual void SetPose(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) override;
	virtual void SetKinematicTarget(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) override;

	virtual DirectX::XMFLOAT3 GetLinearVelocity() const override;
	virtual void SetLinearVelocity(const DirectX::XMFLOAT3& velocity) override;
	virtual DirectX::XMFLOAT3 GetAngularVelocity() const override;
	virtual void SetAngularVelocity(const DirectX::XMFLOAT3& velocity) override;

	virtual void AddForce(const DirectX::XMFLOAT3& force) override;
	virtual void AddImpulse(const DirectX::XMFLOAT3& impulse) override;

	virtual void AddForceAtPosition(const DirectX::XMFLOAT3& force, const DirectX::XMFLOAT3& position) override;
	virtual void AddImpulseAtPosition(const DirectX::XMFLOAT3& impulse, const DirectX::XMFLOAT3& position) override;

	virtual void AddTorque(const DirectX::XMFLOAT3& torque) override;
	virtual void AddAngularImpulse(const DirectX::XMFLOAT3& impulse) override;

	virtual DirectX::XMFLOAT3 GetVelocityAtPosition(const DirectX::XMFLOAT3& position) const override;

	virtual bool IsSleeping() const override;
	virtual void WakeUp() override;
	virtual void PutToSleep() override;
	virtual void RestoreSleep() override;

public: // height fields
	virtual void UpdateHeightField(const PhysicsHeightFieldShape& shape, const GridRect& changed) override;

public: // properties
	virtual float GetMass() const override;
	virtual void SetMass(float mass) override;

	virtual DirectX::XMFLOAT3 GetCenterOfMass() const override;
	virtual void SetCenterOfMass(const DirectX::XMFLOAT3& centerOfMass) override;

	virtual float GetLinearDamping() const override;
	virtual void SetLinearDamping(float damping) override;
	virtual float GetAngularDamping() const override;
	virtual void SetAngularDamping(float damping) override;

	virtual PhysicsAxisLock GetLockedAxes() const override;
	virtual void SetLockedAxes(const PhysicsAxisLock& lockedAxes) override;

	virtual bool GetGravityEnabled() const override;
	virtual void SetGravityEnabled(bool enabled) override;

public: // used by the world
	// releases the actor, afterwards the body can only be destroyed
	void Detach();

	std::uint64_t GetId() const;

	// null for static bodies
	const physx::PxRigidDynamic* GetRigidDynamicIfAny() const;

	// before and after the step for which a body with RestoreSleep is awake
	void PrepareSleepStep(float fixedTimestep);
	void FinishSleepStep();

public: // joints
	virtual std::size_t GetJointCount() const override;
	virtual PhysicsJoint& GetJoint(std::size_t index) const override;

public: // used by joints
	physx::PxRigidActor& GetActor() const; // throws when detached

	bool BelongsTo(const PhysXEvents& events) const;

	void AddJoint(PhysXJoint& joint);
	void RemoveJoint(PhysXJoint& joint);

	// solver and sleep settings follow from the joints of the body
	void UpdateJointSettings();

	// does nothing for bodies which can't sleep, never throws
	void WakeForJoint();

private:
	physx::PxRigidDynamic& GetRigidDynamic() const;
	physx::PxRigidDynamic& GetSimulatedBody() const;

	// wakes a sleeping body, kinematic ones have no sleep to end
	static void WakeIfSimulated(physx::PxRigidDynamic& rigidDynamic);

	// whether RestoreSleep was called, no step followed and nothing woke the body
	bool IsHeld() const;

	// before this body goes or moves away: held bodies don't know yet that they touch it, PhysX would not wake them
	void WakeHeldNeighbours() const;

private:
	std::shared_ptr<PhysXFoundation> m_foundation; // errors are reported through it
	std::shared_ptr<const PhysXGeometry> m_geometry;
	physx::PxRigidActor* m_pActor = nullptr;
	PhysXEvents* m_pEvents = nullptr; // of the world, only valid while there is an actor
	std::uint64_t m_id = 0;
	PhysicsMotionType m_motionType;
	unsigned int m_layer;
	bool m_isTrigger;
	void* m_pUserData = nullptr;
	std::optional<DirectX::XMFLOAT3> m_centerOfMass; // set by hand, kept when mass changes

	std::vector<PhysXJoint*> m_joints; // not owned

	// of the actor before it had joints
	physx::PxU32 m_positionIterations = 0;
	physx::PxU32 m_velocityIterations = 0;
	float m_sleepThreshold = 0.0f;

	RestingBodies* m_pRestingBodies = nullptr; // of the world, only valid while there is an actor
	std::optional<physx::PxTransform> m_restingPose; // from RestoreSleep until the next step
};
