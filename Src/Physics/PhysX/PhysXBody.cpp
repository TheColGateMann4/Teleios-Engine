#include "PhysXBody.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXEvents.h"
#include "Physics/PhysX/PhysXFoundation.h"
#include "Physics/PhysX/PhysXGeometry.h"
#include "Physics/PhysX/PhysXJoint.h"

using PhysXConversions::FromPx;
using PhysXConversions::ToPx;

namespace
{
	// of bodies with joints, chains stretch too much with the default of 4. More velocity iterations don't help
	constexpr physx::PxU32 jointPositionIterations = 32;
	constexpr physx::PxU32 jointVelocityIterations = 1;
}

PhysXBody::PhysXBody(std::shared_ptr<PhysXFoundation> foundation, std::shared_ptr<const PhysXGeometry> geometry, PhysXEvents& events, std::uint64_t id, physx::PxRigidActor* pActor, const PhysicsBodyDescription& description)
	:
	m_foundation(std::move(foundation)),
	m_geometry(std::move(geometry)),
	m_pActor(pActor),
	m_pEvents(&events),
	m_id(id),
	m_motionType(description.motionType),
	m_layer(description.layer),
	m_isTrigger(description.isTrigger),
	m_pUserData(description.userData),
	m_centerOfMass(description.centerOfMass)
{
	m_pActor->userData = this;

	if (const physx::PxRigidDynamic* pRigidDynamic = m_pActor->is<physx::PxRigidDynamic>())
	{
		pRigidDynamic->getSolverIterationCounts(m_positionIterations, m_velocityIterations);
		m_sleepThreshold = pRigidDynamic->getSleepThreshold();
	}
}

PhysXBody::~PhysXBody()
{
	// a detached body has no world which could be told
	if (m_pActor != nullptr)
		m_pEvents->RemoveBody(*this);

	// errors reported here stay collected, the next call which checks them throws
	Detach();
}

void PhysXBody::Detach()
{
	// joints keep pointers to the actor, they have to be released first. Detaching removes them from the list
	while (!m_joints.empty())
		m_joints.back()->Detach();

	if (m_pActor != nullptr)
		m_pActor->release();

	m_pActor = nullptr;
}

std::uint64_t PhysXBody::GetId() const
{
	return m_id;
}

const physx::PxRigidDynamic* PhysXBody::GetRigidDynamicIfAny() const
{
	return GetActor().is<physx::PxRigidDynamic>();
}

bool PhysXBody::BelongsTo(const PhysXEvents& events) const
{
	return m_pEvents == &events;
}

std::size_t PhysXBody::GetJointCount() const
{
	GetActor();

	return m_joints.size();
}

PhysicsJoint& PhysXBody::GetJoint(std::size_t index) const
{
	GetActor();

	THROW_INTERNAL_ERROR_IF("Physics body has no joint with this index", index >= m_joints.size());

	return m_joints[index]->GetInterface();
}

void PhysXBody::AddJoint(PhysXJoint& joint)
{
	m_joints.push_back(&joint);
}

void PhysXBody::RemoveJoint(PhysXJoint& joint)
{
	std::erase(m_joints, &joint);
	UpdateJointSettings();
}

void PhysXBody::UpdateJointSettings()
{
	physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return;

	bool isJointed = false;
	bool isDriven = false;

	for (const PhysXJoint* pJoint : m_joints)
		if (!pJoint->HasBroken())
		{
			isJointed = true;
			isDriven |= pJoint->HasRunningMotor();
		}

	pRigidDynamic->setSolverIterationCounts(isJointed ? jointPositionIterations : m_positionIterations, isJointed ? jointVelocityIterations : m_velocityIterations);

	// a slow motor would otherwise let the body fall asleep
	pRigidDynamic->setSleepThreshold(isDriven ? 0.0f : m_sleepThreshold);
}

void PhysXBody::WakeForJoint()
{
	if (physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>())
		WakeIfSimulated(*pRigidDynamic);
}

PhysicsMotionType PhysXBody::GetMotionType() const
{
	GetActor();

	return m_motionType;
}

unsigned int PhysXBody::GetLayer() const
{
	GetActor();

	return m_layer;
}

bool PhysXBody::IsTrigger() const
{
	GetActor();

	return m_isTrigger;
}

void* PhysXBody::GetUserData() const
{
	GetActor();

	return m_pUserData;
}

void PhysXBody::SetReportsContacts(bool reportsContacts)
{
	physx::PxRigidActor& actor = GetActor();

	std::vector<physx::PxShape*> shapes(actor.getNbShapes());
	actor.getShapes(shapes.data(), static_cast<physx::PxU32>(shapes.size()));

	for (physx::PxShape* pShape : shapes)
	{
		physx::PxFilterData data = pShape->getSimulationFilterData();
		data.word1 = reportsContacts ? 1u : 0u;
		pShape->setSimulationFilterData(data);
	}

	// as for changed layers: existing pairs are filtered again, and sleeping bodies woken up to notice it
	m_pEvents->Refilter(*this);
	actor.getScene()->resetFiltering(actor);

	if (physx::PxRigidDynamic* pRigidDynamic = actor.is<physx::PxRigidDynamic>())
		WakeIfSimulated(*pRigidDynamic);

	m_foundation->ThrowIfErrorsReported();
}

PhysicsPose PhysXBody::GetPose() const
{
	return FromPx(GetActor().getGlobalPose());
}

void PhysXBody::SetPose(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
{
	GetActor().setGlobalPose(ToPx(position, rotation));
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::SetKinematicTarget(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	THROW_OBJECT_STATE_ERROR_IF("Only kinematic physics body can have a kinematic target", !(rigidDynamic.getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC));

	rigidDynamic.setKinematicTarget(ToPx(position, rotation));
	m_foundation->ThrowIfErrorsReported();
}

DirectX::XMFLOAT3 PhysXBody::GetLinearVelocity() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return { 0.0f, 0.0f, 0.0f };

	return FromPx(pRigidDynamic->getLinearVelocity());
}

void PhysXBody::SetLinearVelocity(const DirectX::XMFLOAT3& velocity)
{
	GetSimulatedBody().setLinearVelocity(ToPx(velocity));
	m_foundation->ThrowIfErrorsReported();
}

DirectX::XMFLOAT3 PhysXBody::GetAngularVelocity() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return { 0.0f, 0.0f, 0.0f };

	return FromPx(pRigidDynamic->getAngularVelocity());
}

void PhysXBody::SetAngularVelocity(const DirectX::XMFLOAT3& velocity)
{
	GetSimulatedBody().setAngularVelocity(ToPx(velocity));
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddForce(const DirectX::XMFLOAT3& force)
{
	GetSimulatedBody().addForce(ToPx(force), physx::PxForceMode::eFORCE);
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddImpulse(const DirectX::XMFLOAT3& impulse)
{
	GetSimulatedBody().addForce(ToPx(impulse), physx::PxForceMode::eIMPULSE);
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddForceAtPosition(const DirectX::XMFLOAT3& force, const DirectX::XMFLOAT3& position)
{
	physx::PxRigidBodyExt::addForceAtPos(GetSimulatedBody(), ToPx(force), ToPx(position), physx::PxForceMode::eFORCE);
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddImpulseAtPosition(const DirectX::XMFLOAT3& impulse, const DirectX::XMFLOAT3& position)
{
	physx::PxRigidBodyExt::addForceAtPos(GetSimulatedBody(), ToPx(impulse), ToPx(position), physx::PxForceMode::eIMPULSE);
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddTorque(const DirectX::XMFLOAT3& torque)
{
	GetSimulatedBody().addTorque(ToPx(torque), physx::PxForceMode::eFORCE);
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::AddAngularImpulse(const DirectX::XMFLOAT3& impulse)
{
	GetSimulatedBody().addTorque(ToPx(impulse), physx::PxForceMode::eIMPULSE);
	m_foundation->ThrowIfErrorsReported();
}

DirectX::XMFLOAT3 PhysXBody::GetVelocityAtPosition(const DirectX::XMFLOAT3& position) const
{
	const physx::PxVec3 point = ToPx(position);
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return { 0.0f, 0.0f, 0.0f };

	// linear velocity is that of the center of mass
	const physx::PxVec3 center = pRigidDynamic->getGlobalPose().transform(pRigidDynamic->getCMassLocalPose().p);

	return FromPx(pRigidDynamic->getLinearVelocity() + pRigidDynamic->getAngularVelocity().cross(point - center));
}

bool PhysXBody::IsSleeping() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	return pRigidDynamic == nullptr || pRigidDynamic->isSleeping();
}

void PhysXBody::WakeUp()
{
	GetSimulatedBody().wakeUp();
	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::UpdateHeightField(const PhysicsHeightFieldShape& shape, const GridRect& changed)
{
	physx::PxRigidActor& actor = GetActor();

	physx::PxShape* pShape = nullptr;

	THROW_OBJECT_STATE_ERROR_IF("Physics body has no height field which could be changed",
		actor.getNbShapes() != 1 || actor.getShapes(&pShape, 1) != 1 || pShape->getGeometry().getType() != physx::PxGeometryType::eHEIGHTFIELD);

	const physx::PxHeightFieldGeometry previous = static_cast<const physx::PxHeightFieldGeometry&>(pShape->getGeometry());

	// changes the cooked field of the shape, if it isn't up to date
	const std::vector<PhysXShapePart> parts = m_geometry->GetParts(shape);
	const physx::PxHeightFieldGeometry& next = static_cast<const physx::PxHeightFieldGeometry&>(parts.front().geometry.any());

	THROW_INTERNAL_ERROR_IF("A height field can only be changed by one with the same samples, size and heights",
		next.heightField->getNbRows() != previous.heightField->getNbRows() || next.rowScale != previous.rowScale
		|| next.heightScale != previous.heightScale || pShape->getLocalPose().p.y != parts.front().pose.p.y);

	// also for the field which the shape had already, PhysX does not see changes of its samples by itself
	pShape->setGeometry(next);
	m_foundation->ThrowIfErrorsReported();

	physx::PxScene* pScene = actor.getScene();

	if (changed.IsEmpty() || pScene == nullptr)
		return;

	// what rests on the changed part has to notice. It is as high as the field can be
	{
		constexpr float margin = 0.1f;

		const PhysicsHeightFieldShape& field = shape;
		const float cellSize = field.GetSize() / static_cast<float>(field.GetSamplesPerSide() - 1);

		// cells on both sides of a changed sample
		const physx::PxVec3 low((static_cast<float>(changed.x) - 1.0f) * cellSize, field.GetLowestHeight(), (static_cast<float>(changed.z) - 1.0f) * cellSize);
		const physx::PxVec3 high(static_cast<float>(changed.x + changed.width) * cellSize, field.GetLowestHeight() + field.GetHeightRange(),
			static_cast<float>(changed.z + changed.depth) * cellSize);

		const physx::PxTransform pose = actor.getGlobalPose();
		const physx::PxBoxGeometry box((high - low) * 0.5f + physx::PxVec3(margin));

		struct Touched : physx::PxOverlapCallback
		{
			physx::PxOverlapHit buffer[64];
			std::vector<physx::PxRigidDynamic*> bodies;

			Touched() : physx::PxOverlapCallback(buffer, 64) {}

			virtual physx::PxAgain processTouches(const physx::PxOverlapHit* hits, physx::PxU32 count) override
			{
				for (physx::PxU32 i = 0; i < count; i++)
					if (physx::PxRigidDynamic* pBody = hits[i].actor->is<physx::PxRigidDynamic>())
						bodies.push_back(pBody);

				return true;
			}
		} touched;

		const physx::PxQueryFilterData filter(physx::PxQueryFlag::eDYNAMIC | physx::PxQueryFlag::eNO_BLOCK);

		pScene->overlap(box, physx::PxTransform(pose.transform((low + high) * 0.5f), pose.q), touched, filter);

		for (physx::PxRigidDynamic* pBody : touched.bodies)
			WakeIfSimulated(*pBody);
	}

	m_foundation->ThrowIfErrorsReported();
}

float PhysXBody::GetMass() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	return pRigidDynamic == nullptr ? 0.0f : pRigidDynamic->getMass();
}

void PhysXBody::SetMass(float mass)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	THROW_INTERNAL_ERROR_IF("Mass of physics body has to be positive", !(mass > 0.0f) || !std::isfinite(mass));

	PhysXGeometry::UpdateMass(rigidDynamic, mass, m_centerOfMass);
	m_foundation->ThrowIfErrorsReported();
}

DirectX::XMFLOAT3 PhysXBody::GetCenterOfMass() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return { 0.0f, 0.0f, 0.0f };

	return FromPx(pRigidDynamic->getCMassLocalPose().p);
}

void PhysXBody::SetCenterOfMass(const DirectX::XMFLOAT3& centerOfMass)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	ToPx(centerOfMass); // throws before anything is changed

	PhysXGeometry::UpdateMass(rigidDynamic, rigidDynamic.getMass(), centerOfMass);
	m_centerOfMass = centerOfMass;

	WakeIfSimulated(rigidDynamic);
	m_foundation->ThrowIfErrorsReported();
}

float PhysXBody::GetLinearDamping() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	return pRigidDynamic == nullptr ? 0.0f : pRigidDynamic->getLinearDamping();
}

void PhysXBody::SetLinearDamping(float damping)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	THROW_INTERNAL_ERROR_IF("Damping of physics body has to be zero or positive", !(damping >= 0.0f) || !std::isfinite(damping));

	rigidDynamic.setLinearDamping(damping);
	m_foundation->ThrowIfErrorsReported();
}

float PhysXBody::GetAngularDamping() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	return pRigidDynamic == nullptr ? 0.0f : pRigidDynamic->getAngularDamping();
}

void PhysXBody::SetAngularDamping(float damping)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	THROW_INTERNAL_ERROR_IF("Damping of physics body has to be zero or positive", !(damping >= 0.0f) || !std::isfinite(damping));

	rigidDynamic.setAngularDamping(damping);
	m_foundation->ThrowIfErrorsReported();
}

PhysicsAxisLock PhysXBody::GetLockedAxes() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	if (pRigidDynamic == nullptr)
		return {};

	return PhysXConversions::FromPx(pRigidDynamic->getRigidDynamicLockFlags());
}

void PhysXBody::SetLockedAxes(const PhysicsAxisLock& lockedAxes)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	const physx::PxRigidDynamicLockFlags previous = rigidDynamic.getRigidDynamicLockFlags();
	const physx::PxRigidDynamicLockFlags next = PhysXConversions::ToPx(lockedAxes);

	rigidDynamic.setRigidDynamicLockFlags(next);

	// an axis which was unlocked can let the body move again
	if ((static_cast<unsigned int>(previous) & ~static_cast<unsigned int>(next)) != 0)
		WakeIfSimulated(rigidDynamic);

	m_foundation->ThrowIfErrorsReported();
}

bool PhysXBody::GetGravityEnabled() const
{
	const physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	return pRigidDynamic != nullptr && !(pRigidDynamic->getActorFlags() & physx::PxActorFlag::eDISABLE_GRAVITY);
}

void PhysXBody::SetGravityEnabled(bool enabled)
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	const bool wasEnabled = !(rigidDynamic.getActorFlags() & physx::PxActorFlag::eDISABLE_GRAVITY);

	rigidDynamic.setActorFlag(physx::PxActorFlag::eDISABLE_GRAVITY, !enabled);

	if (enabled && !wasEnabled)
		WakeIfSimulated(rigidDynamic);

	m_foundation->ThrowIfErrorsReported();
}

void PhysXBody::WakeIfSimulated(physx::PxRigidDynamic& rigidDynamic)
{
	if (!(rigidDynamic.getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC) && rigidDynamic.getScene() != nullptr)
		rigidDynamic.wakeUp();
}

physx::PxRigidActor& PhysXBody::GetActor() const
{
	THROW_OBJECT_STATE_ERROR_IF("Physics body is detached, its world was destroyed", m_pActor == nullptr);

	return *m_pActor;
}

physx::PxRigidDynamic& PhysXBody::GetRigidDynamic() const
{
	physx::PxRigidDynamic* pRigidDynamic = GetActor().is<physx::PxRigidDynamic>();

	THROW_OBJECT_STATE_ERROR_IF("Static physics body can't be used for this operation", pRigidDynamic == nullptr);

	return *pRigidDynamic;
}

physx::PxRigidDynamic& PhysXBody::GetSimulatedBody() const
{
	physx::PxRigidDynamic& rigidDynamic = GetRigidDynamic();

	THROW_OBJECT_STATE_ERROR_IF("Kinematic physics body can't be used for this operation", rigidDynamic.getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC);

	return rigidDynamic;
}
