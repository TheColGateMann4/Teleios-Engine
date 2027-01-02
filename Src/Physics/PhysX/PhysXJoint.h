#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsJoint.h"

#include <physx/PxPhysicsAPI.h>

class PhysXBody;
class PhysXEvents;
class PhysXFoundation;

// internal to the PhysX backend
// state and lifetime which all joint types share. B is the first actor of the PhysX joint and A the second, so PhysX
// measures A relative to B
class PhysXJoint
{
public:
	// check what all joints share, the derived constructor creates the PhysX joint
	PhysXJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointDescription& description);
	PhysXJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);
	PhysXJoint(const PhysXJoint&) = delete;
	PhysXJoint& operator=(const PhysXJoint&) = delete;
	virtual ~PhysXJoint();

public: // used by the events and bodies
	virtual PhysicsJoint& GetInterface() = 0;

	std::uint64_t GetId() const;

	// these don't throw, also when the joint is detached
	bool HasBroken() const;
	bool HasRunningMotor() const;

	// releases the PhysX joint, has to happen before one of its actors is released
	void Detach();

	// PhysX reported that the joint broke
	void MarkBroken();

	// what has to change after that, outside of the simulation
	void ApplyBreak();

protected:
	struct Releaser
	{
		void operator()(physx::PxJoint* pJoint) const
		{
			pJoint->release();
		}
	};

	template<class JointType>
	using JointPointer = std::unique_ptr<JointType, Releaser>;

public: // the state, also of detached joints
	PhysicsJointState GetStoredState() const;
	void SetStoredWorldFrame(const PhysicsPose& frame);

protected:
	physx::PxPhysics& GetPhysics() const;

	// actors and frames for the PhysX create functions
	physx::PxRigidActor* GetActor0() const;
	physx::PxRigidActor* GetActor1() const;
	physx::PxTransform GetFrame0() const;
	physx::PxTransform GetFrame1() const;

	// puts the frames of the state where a description wants them, for the poses the bodies have. anchorB is where the
	// one of B is
	void SetFrames(const DirectX::XMFLOAT3& anchorB);

	// turns the frames so that their Y axis is along the direction, as far as it is at a right angle to the axis
	void SetSecondAxis(const DirectX::XMFLOAT3& direction);

	// takes over a configured joint and tells the bodies
	void Attach(JointPointer<physx::PxJoint> joint);

	// throws when the joint could not be created
	void CheckCreated(const physx::PxJoint* pJoint) const;

	// throws when detached
	void CheckAttached() const;
	void CheckErrors() const;

	void Wake();
	void SetMotorRunning(bool isRunning);

	PhysicsBody* GetFirstBody() const;
	PhysicsBody* GetSecondBody() const;
	void* GetData() const;

private:
	void CheckBodies() const;
	void RefilterBodies();
	void UpdateBodies();

protected:
	physx::PxJoint* m_pJoint = nullptr;
	PhysicsJointState m_state; // as given, isBroken is in m_isBroken

private:
	std::shared_ptr<PhysXFoundation> m_foundation;
	PhysXEvents* m_pEvents = nullptr; // of the world, only valid while attached
	std::uint64_t m_id = 0;
	PhysXBody* m_pBodyA = nullptr;
	PhysXBody* m_pBodyB = nullptr;

	// of a description, until the frames are set
	physx::PxVec3 m_anchor = physx::PxVec3(0.0f);
	physx::PxQuat m_rotation = physx::PxQuat(physx::PxIdentity);

	void* m_pUserData = nullptr;
	bool m_isBroken = false;
	bool m_isMotorRunning = false;
};

// the methods of PhysicsJoint, for one of its derived interfaces
template<class Interface, PhysicsJointType type>
class PhysXJointImplementation : public Interface, public PhysXJoint
{
public:
	using PhysXJoint::PhysXJoint;

public:
	virtual PhysicsJointType GetType() const override
	{
		CheckAttached();

		return type;
	}

	virtual PhysicsBody* GetBodyA() const override
	{
		CheckAttached();

		return GetFirstBody();
	}

	virtual PhysicsBody* GetBodyB() const override
	{
		CheckAttached();

		return GetSecondBody();
	}

	virtual void* GetUserData() const override
	{
		CheckAttached();

		return GetData();
	}

	virtual bool IsBroken() const override
	{
		CheckAttached();

		return HasBroken();
	}

	virtual bool IsAttached() const override
	{
		return m_pJoint != nullptr;
	}

	virtual PhysicsJoint& GetInterface() override
	{
		return *this;
	}

	virtual PhysicsJointState GetState() const override
	{
		return GetStoredState();
	}

	virtual void SetWorldFrame(const PhysicsPose& frame) override
	{
		SetStoredWorldFrame(frame);
	}
};

class PhysXFixedJoint final : public PhysXJointImplementation<PhysicsFixedJoint, PhysicsJointType::Fixed>
{
public:
	PhysXFixedJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsFixedJointDescription& description);
	PhysXFixedJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);

private:
	void Create();
};

class PhysXHingeJoint final : public PhysXJointImplementation<PhysicsHingeJoint, PhysicsJointType::Hinge>
{
public:
	PhysXHingeJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsHingeJointDescription& description);
	PhysXHingeJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);

public:
	virtual float GetAngle() const override;
	virtual void SetLimits(const std::optional<PhysicsJointLimits>& limits) override;
	virtual void SetMotor(float targetSpeed, float maxTorque) override;
	virtual void SetSpring(float targetAngle, float stiffness, float damping, float maxTorque) override;
	virtual void StopDrive() override;

private:
	void Create();
	void SetDrive(const PhysicsJointDrive& drive);
	void ApplyDrive(const PhysicsJointDrive& drive);
	physx::PxD6Joint& GetD6() const;
};

class PhysXSliderJoint final : public PhysXJointImplementation<PhysicsSliderJoint, PhysicsJointType::Slider>
{
public:
	PhysXSliderJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsSliderJointDescription& description);
	PhysXSliderJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);

public:
	virtual float GetPosition() const override;
	virtual void SetLimits(const std::optional<PhysicsJointLimits>& limits) override;
	virtual void SetMotor(float targetSpeed, float maxForce) override;
	virtual void SetSpring(float targetPosition, float stiffness, float damping, float maxForce) override;
	virtual void StopDrive() override;

private:
	void Create();
	void SetDrive(const PhysicsJointDrive& drive);
	void ApplyDrive(const PhysicsJointDrive& drive);
	physx::PxD6Joint& GetD6() const;
};

class PhysXBallJoint final : public PhysXJointImplementation<PhysicsBallJoint, PhysicsJointType::Ball>
{
public:
	PhysXBallJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsBallJointDescription& description);
	PhysXBallJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);

public:
	virtual void SetLimits(const std::optional<float>& swingLimit, const std::optional<PhysicsJointLimits>& twistLimits) override;

private:
	void Create();
};

class PhysXDistanceJoint final : public PhysXJointImplementation<PhysicsDistanceJoint, PhysicsJointType::Distance>
{
public:
	PhysXDistanceJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsDistanceJointDescription& description);
	PhysXDistanceJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state, PhysicsBody* bodyA,
		PhysicsBody* bodyB, void* userData);

public:
	virtual float GetDistance() const override;
	virtual void SetDistances(float minDistance, float maxDistance) override;

private:
	void Create();
	physx::PxDistanceJoint& GetDistanceJoint() const;
};
