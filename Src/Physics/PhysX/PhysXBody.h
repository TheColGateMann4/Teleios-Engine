#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsBody.h"

#include <physx/PxPhysicsAPI.h>

class PhysXFoundation;

// internal to the PhysX backend
class PhysXBody : public PhysicsBody
{
public:
	// takes ownership of the actor, whose userData is pointed at this object
	PhysXBody(std::shared_ptr<PhysXFoundation> foundation, physx::PxRigidActor* pActor, const PhysicsBodyDescription& description);
	virtual ~PhysXBody() override;

public:
	virtual PhysicsMotionType GetMotionType() const override;
	virtual unsigned int GetLayer() const override;
	virtual bool IsTrigger() const override;
	virtual void* GetUserData() const override;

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

public: // used by the world
	// releases the actor, afterwards the body can only be destroyed
	void Detach();

private:
	physx::PxRigidActor& GetActor() const;
	physx::PxRigidDynamic& GetRigidDynamic() const;
	physx::PxRigidDynamic& GetSimulatedBody() const;

private:
	std::shared_ptr<PhysXFoundation> m_foundation; // errors are reported through it
	physx::PxRigidActor* m_pActor = nullptr;
	PhysicsMotionType m_motionType;
	unsigned int m_layer;
	bool m_isTrigger;
	void* m_pUserData = nullptr;
};
