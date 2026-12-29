#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

#include <physx/PxPhysicsAPI.h>

class PhysXFoundation;

// internal to the PhysX backend
class PhysXWorld : public PhysicsWorld
{
public:
	PhysXWorld(const PhysicsWorldOptions& options);
	virtual ~PhysXWorld() override;

public: // simulation
	virtual void Update(float deltaTime, const std::function<void(float)>& onFixedStep) override;

	virtual float GetInterpolationAlpha() const override;

	virtual void SetLayerCollision(unsigned int layerA, unsigned int layerB, bool enabled) override;

public: // bodies
	virtual std::unique_ptr<PhysicsBody> CreateBody(const PhysicsBodyDescription& description) override;

public: // queries
	virtual std::optional<PhysicsRaycastHit> Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;
	virtual std::vector<PhysicsRaycastHit> RaycastAll(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;
	virtual std::optional<PhysicsRaycastHit> SphereCast(const DirectX::XMFLOAT3& origin, float radius, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;

	virtual std::vector<PhysicsBody*> OverlapSphere(const DirectX::XMFLOAT3& center, float radius, const PhysicsQueryFilter& filter) const override;
	virtual std::vector<PhysicsBody*> OverlapBox(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const override;

private:
	// releases PhysX objects owned through unique_ptr
	struct Releaser
	{
		template<class Type>
		void operator()(Type* pObject) const
		{
			pObject->release();
		}
	};

private:
	physx::PxMaterial& GetMaterial(float friction, float restitution);
	physx::PxConvexMesh& GetPyramid(const DirectX::XMFLOAT3& halfExtents);

	std::vector<physx::PxActor*> GetActors() const;

	std::vector<PhysicsBody*> Overlap(const physx::PxGeometry& geometry, const physx::PxTransform& pose, const PhysicsQueryFilter& filter) const;

private:
	static constexpr unsigned int layerCount = 32;

	// the scene uses the dispatcher, both need the foundation
	std::shared_ptr<PhysXFoundation> m_foundation;
	std::unique_ptr<physx::PxDefaultCpuDispatcher, Releaser> m_dispatcher;
	std::unique_ptr<physx::PxScene, Releaser> m_scene;

	std::map<std::pair<float, float>, physx::PxMaterial*> m_materials; // key: friction, restitution
	std::map<std::array<float, 3>, physx::PxConvexMesh*> m_pyramids; // key: half extents

	physx::PxU32 m_layerMasks[layerCount] = {};

	float m_fixedTimestep = 0.0f;
	float m_accumulator = 0.0f;
	unsigned int m_maxStepsPerUpdate = 0;
};
