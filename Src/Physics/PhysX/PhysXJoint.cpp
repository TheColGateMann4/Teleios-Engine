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
	m_bodiesCollide(description.bodiesCollide),
	m_breakForce(description.breakForce),
	m_breakTorque(description.breakTorque),
	m_pUserData(description.userData)
{
	THROW_INTERNAL_ERROR_IF("Physics joint has no body A", m_pBodyA == nullptr);
	THROW_INTERNAL_ERROR_IF("Physics joint needs two different bodies", m_pBodyA == m_pBodyB);

	// GetMotionType throws for detached bodies
	const PhysicsMotionType typeA = m_pBodyA->GetMotionType();
	const PhysicsMotionType typeB = m_pBodyB == nullptr ? PhysicsMotionType::Static : m_pBodyB->GetMotionType();

	THROW_INTERNAL_ERROR_IF("Body of physics joint belongs to another world", !m_pBodyA->BelongsTo(events) || (m_pBodyB != nullptr && !m_pBodyB->BelongsTo(events)));
	THROW_INTERNAL_ERROR_IF("Body A of physics joint can't be static", typeA == PhysicsMotionType::Static);
	THROW_INTERNAL_ERROR_IF("One body of a physics joint has to be dynamic", typeA != PhysicsMotionType::Dynamic && typeB != PhysicsMotionType::Dynamic);

	THROW_INTERNAL_ERROR_IF("Break force and torque of physics joint have to be positive", !(m_breakForce > 0.0f) || !(m_breakTorque > 0.0f));

	m_anchor = ToPx(description.anchor);

	physx::PxVec3 axis = ToPx(description.axis);

	THROW_INTERNAL_ERROR_IF("Axis of physics joint can't be zero", axis.normalize() <= 0.0f);

	// joints of PhysX work along X
	m_rotation = physx::PxShortestRotation(physx::PxVec3(1.0f, 0.0f, 0.0f), axis).getNormalized();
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

physx::PxTransform PhysXJoint::GetFrame0(const DirectX::XMFLOAT3& anchorB) const
{
	const physx::PxTransform frame(ToPx(anchorB), m_rotation);
	const physx::PxRigidActor* pActor = GetActor0();

	return pActor == nullptr ? frame : pActor->getGlobalPose().transformInv(frame);
}

physx::PxTransform PhysXJoint::GetFrame1() const
{
	return GetActor1()->getGlobalPose().transformInv(physx::PxTransform(m_anchor, m_rotation));
}

void PhysXJoint::Attach(JointPointer<physx::PxJoint> joint)
{
	joint->userData = this;
	joint->setBreakForce(std::min(m_breakForce, PX_MAX_F32), std::min(m_breakTorque, PX_MAX_F32));
	joint->setConstraintFlag(physx::PxConstraintFlag::eCOLLISION_ENABLED, m_bodiesCollide);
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
	if (m_bodiesCollide || m_pBodyB == nullptr)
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
	JointPointer<physx::PxFixedJoint> joint(physx::PxFixedJointCreate(GetPhysics(), GetActor0(), GetFrame0(description.anchor), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	Attach(JointPointer<physx::PxJoint>(joint.release()));
}

PhysXHingeJoint::PhysXHingeJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsHingeJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	CheckAngleLimits(description.limits);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(description.anchor), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	ApplyTwistLimits(*joint, description.limits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));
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

	ApplyTwistLimits(joint, limits);
	Wake();
	CheckErrors();
}

void PhysXHingeJoint::SetMotor(float targetSpeed, float maxTorque)
{
	physx::PxD6Joint& joint = GetD6();

	CheckFinite(targetSpeed);
	CheckNotNegative(maxTorque);

	joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive(0.0f, motorDamping, maxTorque));
	// PhysX turns the other way than the angle it measures
	joint.setDriveVelocity(physx::PxVec3(0.0f), physx::PxVec3(-targetSpeed, 0.0f, 0.0f));

	SetMotorRunning(targetSpeed != 0.0f);
	Wake();
	CheckErrors();
}

void PhysXHingeJoint::SetSpring(float targetAngle, float stiffness, float damping, float maxTorque)
{
	physx::PxD6Joint& joint = GetD6();

	CheckAngle(targetAngle);
	CheckNotNegative(stiffness);
	CheckNotNegative(damping);
	CheckNotNegative(maxTorque);

	joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive(stiffness, damping, maxTorque));
	joint.setDrivePosition(physx::PxTransform(physx::PxQuat(targetAngle, physx::PxVec3(1.0f, 0.0f, 0.0f))));
	joint.setDriveVelocity(physx::PxVec3(0.0f), physx::PxVec3(0.0f));

	SetMotorRunning(false);
	Wake();
	CheckErrors();
}

void PhysXHingeJoint::StopDrive()
{
	physx::PxD6Joint& joint = GetD6();

	joint.setDrive(physx::PxD6Drive::eTWIST, physx::PxD6JointDrive());
	joint.setDriveVelocity(physx::PxVec3(0.0f), physx::PxVec3(0.0f));

	SetMotorRunning(false);
	Wake();
	CheckErrors();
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
	if (description.limits)
		CheckLimits(*description.limits);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(description.anchor), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	ApplySliderLimits(GetPhysics(), *joint, description.limits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));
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

	ApplySliderLimits(GetPhysics(), joint, limits);
	Wake();
	CheckErrors();
}

void PhysXSliderJoint::SetMotor(float targetSpeed, float maxForce)
{
	physx::PxD6Joint& joint = GetD6();

	CheckFinite(targetSpeed);
	CheckNotNegative(maxForce);

	joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive(0.0f, motorDamping, maxForce));
	joint.setDriveVelocity(physx::PxVec3(targetSpeed, 0.0f, 0.0f), physx::PxVec3(0.0f));

	SetMotorRunning(targetSpeed != 0.0f);
	Wake();
	CheckErrors();
}

void PhysXSliderJoint::SetSpring(float targetPosition, float stiffness, float damping, float maxForce)
{
	physx::PxD6Joint& joint = GetD6();

	CheckFinite(targetPosition);
	CheckNotNegative(stiffness);
	CheckNotNegative(damping);
	CheckNotNegative(maxForce);

	joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive(stiffness, damping, maxForce));
	joint.setDrivePosition(physx::PxTransform(physx::PxVec3(targetPosition, 0.0f, 0.0f)));
	joint.setDriveVelocity(physx::PxVec3(0.0f), physx::PxVec3(0.0f));

	SetMotorRunning(false);
	Wake();
	CheckErrors();
}

void PhysXSliderJoint::StopDrive()
{
	physx::PxD6Joint& joint = GetD6();

	joint.setDrive(physx::PxD6Drive::eX, physx::PxD6JointDrive());
	joint.setDriveVelocity(physx::PxVec3(0.0f), physx::PxVec3(0.0f));

	SetMotorRunning(false);
	Wake();
	CheckErrors();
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
	CheckSwingLimit(description.swingLimit);
	CheckSwingLimits(description.swingLimits);
	CheckAngleLimits(description.twistLimits);

	if (description.swingLimits)
		SetSecondAxis(description.swingAxis);

	JointPointer<physx::PxD6Joint> joint(physx::PxD6JointCreate(GetPhysics(), GetActor0(), GetFrame0(description.anchor), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	if (description.swingLimits)
		ApplySwingLimits(*joint, *description.swingLimits);
	else
		ApplySwingLimit(*joint, description.swingLimit);

	ApplyTwistLimits(*joint, description.twistLimits);

	Attach(JointPointer<physx::PxJoint>(joint.release()));
}

void PhysXBallJoint::SetLimits(const std::optional<float>& swingLimit, const std::optional<PhysicsJointLimits>& twistLimits)
{
	CheckAttached();
	CheckSwingLimit(swingLimit);
	CheckAngleLimits(twistLimits);

	physx::PxD6Joint& joint = *static_cast<physx::PxD6Joint*>(m_pJoint);

	ApplySwingLimit(joint, swingLimit);
	ApplyTwistLimits(joint, twistLimits);
	Wake();
	CheckErrors();
}

PhysXDistanceJoint::PhysXDistanceJoint(std::shared_ptr<PhysXFoundation> foundation, PhysXEvents& events, std::uint64_t id, const PhysicsDistanceJointDescription& description)
	:
	PhysXJointImplementation(std::move(foundation), events, id, description)
{
	CheckDistances(description.minDistance, description.maxDistance);
	CheckNotNegative(description.stiffness);
	CheckNotNegative(description.damping);

	JointPointer<physx::PxDistanceJoint> joint(physx::PxDistanceJointCreate(GetPhysics(), GetActor0(), GetFrame0(description.anchorB), GetActor1(), GetFrame1()));
	CheckCreated(joint.get());

	// the default lets hard limits act 2.5 cm early
	joint->setTolerance(0.001f);
	ApplyDistances(*joint, description.minDistance, description.maxDistance);

	if (description.stiffness > 0.0f || description.damping > 0.0f)
	{
		joint->setStiffness(description.stiffness);
		joint->setDamping(description.damping);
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

	ApplyDistances(joint, minDistance, maxDistance);
	Wake();
	CheckErrors();
}

physx::PxDistanceJoint& PhysXDistanceJoint::GetDistanceJoint() const
{
	CheckAttached();

	return *static_cast<physx::PxDistanceJoint*>(m_pJoint);
}
