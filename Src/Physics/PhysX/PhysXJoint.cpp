#include "PhysXJoint.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXBody.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXEvents.h"
#include "Physics/PhysX/PhysXFoundation.h"

#include <algorithm>

using PhysXConversions::ToPx;

namespace
{
	// a motor reaches its speed at once, as far as its force allows
	constexpr float motorDamping = 1.0e6f;

	// limits of angles stay clear of half a turn, PhysX can't tell both sides of it apart
	void CheckAngle(float angle)
	{
		THROW_INTERNAL_ERROR_IF("Angle of physics joint has to be inside of (-pi, pi)", !(angle > -_pi && angle < _pi));
	}

	void CheckLimits(const PhysicsJointLimits& limits)
	{
		THROW_INTERNAL_ERROR_IF("Limits of physics joint have to be finite, and lower not above upper", !std::isfinite(limits.lower) || !std::isfinite(limits.upper) || !(limits.lower <= limits.upper));
	}

	void CheckAngleLimits(const std::optional<PhysicsJointLimits>& limits)
	{
		if (!limits)
			return;

		CheckLimits(*limits);
		CheckAngle(limits->lower);
		CheckAngle(limits->upper);
	}

	void CheckSwingLimit(const std::optional<float>& swingLimit)
	{
		THROW_INTERNAL_ERROR_IF("Swing limit of physics joint has to be inside of (0, pi)", swingLimit && !(*swingLimit > 0.0f && *swingLimit < _pi));
	}

	void CheckNotNegative(float value)
	{
		THROW_INTERNAL_ERROR_IF("Force, stiffness and damping of physics joint have to be finite, and zero or positive", !(value >= 0.0f) || !std::isfinite(value));
	}

	void CheckFinite(float value)
	{
		THROW_INTERNAL_ERROR_IF("Target of physics joint has to be finite", !std::isfinite(value));
	}

	void CheckDistances(float minDistance, float maxDistance)
	{
		THROW_INTERNAL_ERROR_IF("Min distance of physics joint has to be finite, and zero or positive", !(minDistance >= 0.0f) || !std::isfinite(minDistance));
		THROW_INTERNAL_ERROR_IF("Max distance of physics joint can't be below the min distance", !(maxDistance >= minDistance));
	}

	// false for NaN too
	bool IsInRange(float x, float y, float z)
	{
		constexpr float largestPosition = 1.0e9f;

		return std::fabs(x) <= largestPosition && std::fabs(y) <= largestPosition && std::fabs(z) <= largestPosition;
	}

	// frames of a state can come from a damaged file
	void CheckFrame(const PhysicsPose& frame)
	{
		THROW_INTERNAL_ERROR_IF("Frame of physics joint is out of range", !IsInRange(frame.position.x, frame.position.y, frame.position.z));

		const DirectX::XMFLOAT4& rotation = frame.rotation;
		const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z + rotation.w * rotation.w;

		THROW_INTERNAL_ERROR_IF("Rotation of physics joint can't be normalized", !(lengthSquared > 1.0e-4f && lengthSquared < 1.0e4f));
	}

	// of hinges and sliders, angles for a hinge
	void CheckDrive(const PhysicsJointDrive& drive, bool isAngle)
	{
		switch (drive.type)
		{
			case PhysicsJointDriveType::None:
				return;

			case PhysicsJointDriveType::Motor:
				CheckFinite(drive.target);
				CheckNotNegative(drive.maxForce);
				return;

			case PhysicsJointDriveType::Spring:
				if (isAngle)
					CheckAngle(drive.target);
				else
					CheckFinite(drive.target);

				CheckNotNegative(drive.stiffness);
				CheckNotNegative(drive.damping);
				CheckNotNegative(drive.maxForce);
				return;

			default:
				THROW_INTERNAL_ERROR("Unknown drive of physics joint");
		}
	}

	void ApplyTwistLimits(physx::PxD6Joint& joint, const std::optional<PhysicsJointLimits>& limits)
	{
		// PhysX wants lower below upper
		if (limits)
			joint.setTwistLimit(physx::PxJointAngularLimitPair(limits->lower, std::max(limits->upper, limits->lower + 1.0e-4f)));

		joint.setMotion(physx::PxD6Axis::eTWIST, limits ? physx::PxD6Motion::eLIMITED : physx::PxD6Motion::eFREE);
	}

	void ApplySliderLimits(physx::PxPhysics& physics, physx::PxD6Joint& joint, const std::optional<PhysicsJointLimits>& limits)
	{
		if (limits)
			joint.setLinearLimit(physx::PxD6Axis::eX, physx::PxJointLinearLimitPair(physics.getTolerancesScale(), limits->lower, limits->upper));

		joint.setMotion(physx::PxD6Axis::eX, limits ? physx::PxD6Motion::eLIMITED : physx::PxD6Motion::eFREE);
	}

	void ApplySwingLimit(physx::PxD6Joint& joint, const std::optional<float>& swingLimit)
	{
		const physx::PxD6Motion::Enum motion = swingLimit ? physx::PxD6Motion::eLIMITED : physx::PxD6Motion::eFREE;

		if (swingLimit)
			joint.setSwingLimit(physx::PxJointLimitCone(*swingLimit, *swingLimit));

		joint.setMotion(physx::PxD6Axis::eSWING1, motion);
		joint.setMotion(physx::PxD6Axis::eSWING2, motion);
	}

	void CheckSwingLimits(const std::optional<PhysicsSwingLimits>& limits)
	{
		if (!limits)
			return;

		CheckAngleLimits(limits->y);
		CheckAngleLimits(limits->z);
	}

	void ApplySwingLimits(physx::PxD6Joint& joint, const PhysicsSwingLimits& limits)
	{
		// PhysX wants lower below upper
		joint.setPyramidSwingLimit(physx::PxJointLimitPyramid(limits.y.lower, std::max(limits.y.upper, limits.y.lower + 1.0e-4f),
			limits.z.lower, std::max(limits.z.upper, limits.z.lower + 1.0e-4f)));

		joint.setMotion(physx::PxD6Axis::eSWING1, physx::PxD6Motion::eLIMITED);
		joint.setMotion(physx::PxD6Axis::eSWING2, physx::PxD6Motion::eLIMITED);
	}

	void ApplyDistances(physx::PxDistanceJoint& joint, float minDistance, float maxDistance)
	{
		const bool hasMaximum = std::isfinite(maxDistance);

		joint.setMinDistance(minDistance);

		if (hasMaximum)
			joint.setMaxDistance(maxDistance);

		joint.setDistanceJointFlag(physx::PxDistanceJointFlag::eMIN_DISTANCE_ENABLED, minDistance > 0.0f);
		joint.setDistanceJointFlag(physx::PxDistanceJointFlag::eMAX_DISTANCE_ENABLED, hasMaximum);
	}
}

PhysXJoint::PhysXJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointDescription& description)
	:
	m_foundation(std::move(foundation)),
	m_pEvents(&events),
	m_id(id),
	m_pBodyA(static_cast<PhysXBody*>(description.bodyA)),
	m_pBodyB(static_cast<PhysXBody*>(description.bodyB)),
	m_pUserData(description.userData)
{
	m_state.bodiesCollide = description.bodiesCollide;
	m_state.breakForce = description.breakForce;
	m_state.breakTorque = description.breakTorque;

	CheckBodies();

	m_anchor = ToPx(description.anchor);

	physx::PxVec3 axis = ToPx(description.axis);

	THROW_INTERNAL_ERROR_IF("Axis of physics joint can't be zero", axis.normalize() <= 0.0f);

	// joints of PhysX work along X
	m_rotation = physx::PxShortestRotation(physx::PxVec3(1.0f, 0.0f, 0.0f), axis).getNormalized();
}

PhysXJoint::PhysXJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	m_state(state),
	m_foundation(std::move(foundation)),
	m_pEvents(&events),
	m_id(id),
	m_pBodyA(static_cast<PhysXBody*>(bodyA)),
	m_pBodyB(static_cast<PhysXBody*>(bodyB)),
	m_pUserData(userData)
{
	CheckBodies();
	CheckFrame(m_state.frameA);
	CheckFrame(m_state.frameB);

	// static bodies of a damaged file can be anywhere, PhysX can't solve a joint to one which is that far out
	for (const PhysXBody* pBody : { m_pBodyA, m_pBodyB })
		if (pBody != nullptr)
		{
			const physx::PxVec3 position = pBody->GetActor().getGlobalPose().p;

			THROW_INTERNAL_ERROR_IF("Body of physics joint is out of range", !IsInRange(position.x, position.y, position.z));
		}

	THROW_INTERNAL_ERROR_IF("Only hinge and slider joints have a drive",
		m_state.drive.type != PhysicsJointDriveType::None && m_state.type != PhysicsJointType::Hinge && m_state.type != PhysicsJointType::Slider);
}

void PhysXJoint::CheckBodies() const
{
	THROW_INTERNAL_ERROR_IF("Physics joint has no body A", m_pBodyA == nullptr);
	THROW_INTERNAL_ERROR_IF("Physics joint needs two different bodies", m_pBodyA == m_pBodyB);

	// GetMotionType throws for detached bodies
	const PhysicsMotionType typeA = m_pBodyA->GetMotionType();
	const PhysicsMotionType typeB = m_pBodyB == nullptr ? PhysicsMotionType::Static : m_pBodyB->GetMotionType();

	THROW_INTERNAL_ERROR_IF("Body of physics joint belongs to another world", !m_pBodyA->BelongsTo(*m_pEvents) || (m_pBodyB != nullptr && !m_pBodyB->BelongsTo(*m_pEvents)));
	THROW_INTERNAL_ERROR_IF("Body A of physics joint can't be static", typeA == PhysicsMotionType::Static);
	THROW_INTERNAL_ERROR_IF("One body of a physics joint has to be dynamic", typeA != PhysicsMotionType::Dynamic && typeB != PhysicsMotionType::Dynamic);

	THROW_INTERNAL_ERROR_IF("Break force and torque of physics joint have to be positive", !(m_state.breakForce > 0.0f) || !(m_state.breakTorque > 0.0f));
}

PhysicsJointState PhysXJoint::GetStoredState() const
{
	PhysicsJointState state = m_state;
	state.isBroken = m_isBroken;

	return state;
}

void PhysXJoint::SetStoredWorldFrame(const PhysicsPose& frame)
{
	THROW_INTERNAL_ERROR_IF("Only a physics joint to the world has a frame in it", m_pBodyB != nullptr);
	CheckFrame(frame);

	m_state.frameB = frame;

	if (m_pJoint == nullptr)
		return;

	m_pJoint->setLocalPose(physx::PxJointActorIndex::eACTOR0, ToPx(frame.position, frame.rotation));
	CheckErrors();
}

PhysXJoint::~PhysXJoint()
{
	// errors reported here stay collected, the next call which checks them throws
	Detach();
}

std::uint64_t PhysXJoint::GetId() const
{
	return m_id;
}

bool PhysXJoint::HasBroken() const
{
	return m_isBroken;
}

bool PhysXJoint::HasRunningMotor() const
{
	return m_isMotorRunning;
}

void PhysXJoint::Detach()
{
	if (m_pJoint == nullptr)
		return;

	// also drops a waiting event about this joint
	m_pEvents->RemoveJoint(*this);

	m_pJoint->release();
	m_pJoint = nullptr;

	RefilterBodies();
	Wake();

	m_pBodyA->RemoveJoint(*this);

	if (m_pBodyB != nullptr)
		m_pBodyB->RemoveJoint(*this);
}

void PhysXJoint::MarkBroken()
{
	m_isBroken = true;
}

void PhysXJoint::ApplyBreak()
{
	// the broken constraint would still keep the bodies from colliding
	m_pJoint->setConstraintFlag(physx::PxConstraintFlag::eCOLLISION_ENABLED, true);

	RefilterBodies();
	UpdateBodies();
	Wake();
}

physx::PxPhysics& PhysXJoint::GetPhysics() const
{
	return m_foundation->GetPhysics();
}

void PhysXJoint::SetSecondAxis(const DirectX::XMFLOAT3& direction)
{
	const physx::PxVec3 axis = m_rotation.getBasisVector0();
	physx::PxVec3 second = ToPx(direction);
	second -= axis * second.dot(axis);

	THROW_INTERNAL_ERROR_IF("Second axis of physics joint can't be zero or along its axis", second.normalize() <= 1.0e-4f);

	m_rotation = physx::PxQuat(physx::PxMat33(axis, second, axis.cross(second))).getNormalized();
}

physx::PxRigidActor* PhysXJoint::GetActor0() const
{
	return m_pBodyB == nullptr ? nullptr : &m_pBodyB->GetActor();
}

physx::PxRigidActor* PhysXJoint::GetActor1() const
{
	return &m_pBodyA->GetActor();
}

physx::PxTransform PhysXJoint::GetFrame0() const
{
	return ToPx(m_state.frameB.position, m_state.frameB.rotation);
}

physx::PxTransform PhysXJoint::GetFrame1() const
{
	return ToPx(m_state.frameA.position, m_state.frameA.rotation);
}

void PhysXJoint::SetFrames(const DirectX::XMFLOAT3& anchorB)
{
	const physx::PxTransform frame(ToPx(anchorB), m_rotation);
	const physx::PxRigidActor* pActor = GetActor0();

	m_state.frameB = PhysXConversions::FromPx(pActor == nullptr ? frame : pActor->getGlobalPose().transformInv(frame));
	m_state.frameA = PhysXConversions::FromPx(GetActor1()->getGlobalPose().transformInv(physx::PxTransform(m_anchor, m_rotation)));
}

void PhysXJoint::Attach(JointPointer<physx::PxJoint> joint)
{
	joint->userData = this;
	joint->setBreakForce(std::min(m_state.breakForce, PX_MAX_F32), std::min(m_state.breakTorque, PX_MAX_F32));
	joint->setConstraintFlag(physx::PxConstraintFlag::eCOLLISION_ENABLED, m_state.bodiesCollide);
	joint->setConstraintFlag(physx::PxConstraintFlag::eDRIVE_LIMITS_ARE_FORCES, true);

	CheckErrors();

	m_pBodyA->AddJoint(*this);

	if (m_pBodyB != nullptr)
		m_pBodyB->AddJoint(*this);

	m_pJoint = joint.release();

	RefilterBodies();
	UpdateBodies();
	Wake();
}

void PhysXJoint::CheckCreated(const physx::PxJoint* pJoint) const
{
	CheckErrors();
	THROW_INTERNAL_ERROR_IF("Failed to create physics joint", pJoint == nullptr);
}

void PhysXJoint::CheckAttached() const
{
	THROW_OBJECT_STATE_ERROR_IF("Physics joint is detached, one of its bodies or its world was destroyed", m_pJoint == nullptr);
}

void PhysXJoint::CheckErrors() const
{
	m_foundation->ThrowIfErrorsReported();
}

void PhysXJoint::Wake()
{
	m_pBodyA->WakeForJoint();

	if (m_pBodyB != nullptr)
		m_pBodyB->WakeForJoint();
}

void PhysXJoint::SetMotorRunning(bool isRunning)
{
	m_isMotorRunning = isRunning;

	UpdateBodies();
}

PhysicsBody* PhysXJoint::GetFirstBody() const
{
	return m_pBodyA;
}

PhysicsBody* PhysXJoint::GetSecondBody() const
{
	return m_pBodyB;
}

void* PhysXJoint::GetData() const
{
	return m_pUserData;
}

void PhysXJoint::RefilterBodies()
{
	// whether the two collide may have changed, PhysX does not notice that by itself for pairs it already has
	if (m_state.bodiesCollide || m_pBodyB == nullptr)
		return;

	// one of them is enough, the dynamic one is woken and so finds its touches again
	PhysXBody& body = m_pBodyA->GetMotionType() == PhysicsMotionType::Dynamic ? *m_pBodyA : *m_pBodyB;

	body.GetActor().getScene()->resetFiltering(body.GetActor());
	m_pEvents->Refilter(body);
}

void PhysXJoint::UpdateBodies()
{
	m_pBodyA->UpdateJointSettings();

	if (m_pBodyB != nullptr)
		m_pBodyB->UpdateJointSettings();
}

PhysXFixedJoint::PhysXFixedJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsFixedJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	SetFrames(description.anchor);
	Create();
}

PhysXFixedJoint::PhysXFixedJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	PhysXJointImplementation(std::move(foundation), events, id, state, bodyA, bodyB, userData)
{
	Create();
}

void PhysXFixedJoint::Create()
{
	m_state.type = PhysicsJointType::Fixed;

	JointPointer<physx::PxFixedJoint> joint(physx::PxFixedJointCreate(GetPhysics(), GetActor0(), GetFrame0(), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	Attach(JointPointer<physx::PxJoint>(joint.release()));
}

PhysXHingeJoint::PhysXHingeJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsHingeJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	m_state.limits = description.limits;

	SetFrames(description.anchor);
	Create();
}

PhysXHingeJoint::PhysXHingeJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	PhysXJointImplementation(std::move(foundation), events, id, state, bodyA, bodyB, userData)
{
	Create();
}

void PhysXHingeJoint::Create()
{
	m_state.type = PhysicsJointType::Hinge;

	CheckAngleLimits(m_state.limits);
	CheckDrive(m_state.drive, true);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	ApplyTwistLimits(*joint, m_state.limits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));

	if (m_state.drive.type != PhysicsJointDriveType::None)
	{
		ApplyDrive(m_state.drive);
		CheckErrors();
	}
}

float PhysXHingeJoint::GetAngle() const
{
	physx::PxQuat rotation = GetD6().getRelativeTransform().q;

	if (rotation.w < 0.0f)
		rotation = -rotation;

	return 2.0f * std::atan2(rotation.x, rotation.w);
}

void PhysXHingeJoint::SetLimits(const std::optional<PhysicsJointLimits>& limits)
{
	physx::PxD6Joint& joint = GetD6();

	CheckAngleLimits(limits);

	if (!HasBroken())
		m_state.limits = limits;

	ApplyTwistLimits(joint, limits);
	Wake();
	CheckErrors();
}

void PhysXHingeJoint::SetMotor(float targetSpeed, float maxTorque)
{
	GetD6();

	CheckFinite(targetSpeed);
	CheckNotNegative(maxTorque);

	SetDrive({ PhysicsJointDriveType::Motor, targetSpeed, 0.0f, 0.0f, maxTorque });
}

void PhysXHingeJoint::SetSpring(float targetAngle, float stiffness, float damping, float maxTorque)
{
	GetD6();

	CheckAngle(targetAngle);
	CheckNotNegative(stiffness);
	CheckNotNegative(damping);
	CheckNotNegative(maxTorque);

	SetDrive({ PhysicsJointDriveType::Spring, targetAngle, stiffness, damping, maxTorque });
}

void PhysXHingeJoint::StopDrive()
{
	GetD6();

	SetDrive({});
}

void PhysXHingeJoint::SetDrive(const PhysicsJointDrive& drive)
{
	if (!HasBroken())
		m_state.drive = drive;

	ApplyDrive(drive);
	Wake();
	CheckErrors();
}

void PhysXHingeJoint::ApplyDrive(const PhysicsJointDrive& drive)
{
	physx::PxD6Joint& joint = GetD6();
	physx::PxVec3 velocity(0.0f);

	if (drive.type == PhysicsJointDriveType::Motor)
	{
		joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive(0.0f, motorDamping, drive.maxForce));
		// PhysX turns the other way than the angle it measures
		velocity.x = -drive.target;
	}
	else if (drive.type == PhysicsJointDriveType::Spring)
	{
		joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive(drive.stiffness, drive.damping, drive.maxForce));
		joint.setDrivePosition(physx::PxTransform(physx::PxQuat(drive.target, physx::PxVec3(1.0f, 0.0f, 0.0f))));
	}
	else
		joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive());

	joint.setDriveVelocity(physx::PxVec3(0.0f), velocity);

	SetMotorRunning(drive.type == PhysicsJointDriveType::Motor && drive.target != 0.0f);
}

physx::PxD6Joint& PhysXHingeJoint::GetD6() const
{
	CheckAttached();

	return *static_cast<physx::PxD6Joint*>(m_pJoint);
}

PhysXSliderJoint::PhysXSliderJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsSliderJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	m_state.limits = description.limits;

	SetFrames(description.anchor);
	Create();
}

PhysXSliderJoint::PhysXSliderJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	PhysXJointImplementation(std::move(foundation), events, id, state, bodyA, bodyB, userData)
{
	Create();
}

void PhysXSliderJoint::Create()
{
	m_state.type = PhysicsJointType::Slider;

	if (m_state.limits)
		CheckLimits(*m_state.limits);

	CheckDrive(m_state.drive, false);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	ApplySliderLimits(GetPhysics(), *joint, m_state.limits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));

	if (m_state.drive.type != PhysicsJointDriveType::None)
	{
		ApplyDrive(m_state.drive);
		CheckErrors();
	}
}

float PhysXSliderJoint::GetPosition() const
{
	return GetD6().getRelativeTransform().p.x;
}

void PhysXSliderJoint::SetLimits(const std::optional<PhysicsJointLimits>& limits)
{
	physx::PxD6Joint& joint = GetD6();

	if (limits)
		CheckLimits(*limits);

	if (!HasBroken())
		m_state.limits = limits;

	ApplySliderLimits(GetPhysics(), joint, limits);
	Wake();
	CheckErrors();
}

void PhysXSliderJoint::SetMotor(float targetSpeed, float maxForce)
{
	GetD6();

	CheckFinite(targetSpeed);
	CheckNotNegative(maxForce);

	SetDrive({ PhysicsJointDriveType::Motor, targetSpeed, 0.0f, 0.0f, maxForce });
}

void PhysXSliderJoint::SetSpring(float targetPosition, float stiffness, float damping, float maxForce)
{
	GetD6();

	CheckFinite(targetPosition);
	CheckNotNegative(stiffness);
	CheckNotNegative(damping);
	CheckNotNegative(maxForce);

	SetDrive({ PhysicsJointDriveType::Spring, targetPosition, stiffness, damping, maxForce });
}

void PhysXSliderJoint::StopDrive()
{
	GetD6();

	SetDrive({});
}

void PhysXSliderJoint::SetDrive(const PhysicsJointDrive& drive)
{
	if (!HasBroken())
		m_state.drive = drive;

	ApplyDrive(drive);
	Wake();
	CheckErrors();
}

void PhysXSliderJoint::ApplyDrive(const PhysicsJointDrive& drive)
{
	physx::PxD6Joint& joint = GetD6();
	physx::PxVec3 velocity(0.0f);

	if (drive.type == PhysicsJointDriveType::Motor)
	{
		joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive(0.0f, motorDamping, drive.maxForce));
		velocity.x = drive.target;
	}
	else if (drive.type == PhysicsJointDriveType::Spring)
	{
		joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive(drive.stiffness, drive.damping, drive.maxForce));
		joint.setDrivePosition(physx::PxTransform(physx::PxVec3(drive.target, 0.0f, 0.0f)));
	}
	else
		joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive());

	joint.setDriveVelocity(velocity, physx::PxVec3(0.0f));

	SetMotorRunning(drive.type == PhysicsJointDriveType::Motor && drive.target != 0.0f);
}

physx::PxD6Joint& PhysXSliderJoint::GetD6() const
{
	CheckAttached();

	return *static_cast<physx::PxD6Joint*>(m_pJoint);
}

PhysXBallJoint::PhysXBallJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsBallJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	// swingLimits take the place of swingLimit, which is checked all the same
	CheckSwingLimit(description.swingLimit);

	if (!description.swingLimits)
		m_state.swingLimit = description.swingLimit;

	m_state.swingLimits = description.swingLimits;
	m_state.twistLimits = description.twistLimits;

	if (description.swingLimits)
		SetSecondAxis(description.swingAxis);

	SetFrames(description.anchor);
	Create();
}

PhysXBallJoint::PhysXBallJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	PhysXJointImplementation(std::move(foundation), events, id, state, bodyA, bodyB, userData)
{
	Create();
}

void PhysXBallJoint::Create()
{
	m_state.type = PhysicsJointType::Ball;

	CheckSwingLimit(m_state.swingLimit);
	CheckSwingLimits(m_state.swingLimits);
	CheckAngleLimits(m_state.twistLimits);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	if (m_state.swingLimits)
		ApplySwingLimits(*joint, *m_state.swingLimits);
	else
		ApplySwingLimit(*joint, m_state.swingLimit);

	ApplyTwistLimits(*joint, m_state.twistLimits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));
}

void PhysXBallJoint::SetLimits(const std::optional<float>& swingLimit, const std::optional<PhysicsJointLimits>& twistLimits)
{
	CheckAttached();
	CheckSwingLimit(swingLimit);
	CheckAngleLimits(twistLimits);

	physx::PxD6Joint& joint = *static_cast<physx::PxD6Joint*>(m_pJoint);

	if (!HasBroken())
	{
		m_state.swingLimit = swingLimit;
		m_state.swingLimits.reset();
		m_state.twistLimits = twistLimits;
	}

	ApplySwingLimit(joint, swingLimit);
	ApplyTwistLimits(joint, twistLimits);
	Wake();
	CheckErrors();
}

PhysXDistanceJoint::PhysXDistanceJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsDistanceJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	m_state.minDistance = description.minDistance;
	m_state.maxDistance = description.maxDistance;
	m_state.stiffness = description.stiffness;
	m_state.damping = description.damping;

	SetFrames(description.anchorB);
	Create();
}

PhysXDistanceJoint::PhysXDistanceJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsJointState& state,
	PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
	:
	PhysXJointImplementation(std::move(foundation), events, id, state, bodyA, bodyB, userData)
{
	Create();
}

void PhysXDistanceJoint::Create()
{
	m_state.type = PhysicsJointType::Distance;

	CheckDistances(m_state.minDistance, m_state.maxDistance);
	CheckNotNegative(m_state.stiffness);
	CheckNotNegative(m_state.damping);

	JointPointer<physx::PxDistanceJoint> joint(physx::PxDistanceJointCreate(GetPhysics(), GetActor0(), GetFrame0(), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	// the default lets hard limits act 2.5 cm early
	joint->setTolerance(0.001f);
	ApplyDistances(*joint, m_state.minDistance, m_state.maxDistance);

	if (m_state.stiffness > 0.0f || m_state.damping > 0.0f)
	{
		joint->setStiffness(m_state.stiffness);
		joint->setDamping(m_state.damping);
		joint->setDistanceJointFlag(physx::PxDistanceJointFlag::eSPRING_ENABLED, true);
	}

	Attach(JointPointer<physx::PxJoint>(joint.release()));
}

float PhysXDistanceJoint::GetDistance() const
{
	return GetDistanceJoint().getDistance();
}

void PhysXDistanceJoint::SetDistances(float minDistance, float maxDistance)
{
	physx::PxDistanceJoint& joint = GetDistanceJoint();

	CheckDistances(minDistance, maxDistance);

	if (!HasBroken())
	{
		m_state.minDistance = minDistance;
		m_state.maxDistance = maxDistance;
	}

	ApplyDistances(joint, minDistance, maxDistance);
	Wake();
	CheckErrors();
}

physx::PxDistanceJoint& PhysXDistanceJoint::GetDistanceJoint() const
{
	CheckAttached();

	return *static_cast<physx::PxDistanceJoint*>(m_pJoint);
}
