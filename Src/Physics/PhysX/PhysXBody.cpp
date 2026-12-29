#include "PhysXBody.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXFoundation.h"

using PhysXConversions::FromPx;
using PhysXConversions::ToPx;

PhysXBody::PhysXBody(std::shared_ptr<PhysXFoundation> foundation, physx::PxRigidActor* pActor, const PhysicsBodyDescription& description)
	:
	m_foundation(std::move(foundation)),
	m_pActor(pActor),
	m_motionType(description.motionType),
	m_layer(description.layer),
	m_isTrigger(description.isTrigger),
	m_pUserData(description.userData)
{
	m_pActor->userData = this;
}

PhysXBody::~PhysXBody()
{
	// errors reported here stay collected, the next call which checks them throws
	Detach();
}

void PhysXBody::Detach()
{
	if (m_pActor != nullptr)
		m_pActor->release();

	m_pActor = nullptr;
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
