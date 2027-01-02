#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

#include <physx/PxPhysicsAPI.h>

class PhysXBody;
class PhysXDispatcher;
class PhysXFoundation;
class PhysXEvents;
class PhysXHeightFieldContacts;
class PhysXGeometry;
struct PhysXShapePart;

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

public: // events
	virtual void SetTriggerHandler(std::function<void(const PhysicsTriggerEvent&)> handler) override;
	virtual void SetContactHandler(std::function<void(const PhysicsContactEvent&)> handler) override;
	virtual void SetEventObserver(PhysicsEventObserver* observer) override;
	virtual void SetJointBreakHandler(std::function<void(PhysicsJoint&)> handler) override;

public: // bodies
	virtual std::unique_ptr<PhysicsBody> CreateBody(const PhysicsBodyDescription& description) override;
	virtual std::function<void(const PhysicsShape&)> GetShapeCooker() const override;

public: // joints
	virtual std::unique_ptr<PhysicsFixedJoint> CreateFixedJoint(const PhysicsFixedJointDescription& description) override;
	virtual std::unique_ptr<PhysicsHingeJoint> CreateHingeJoint(const PhysicsHingeJointDescription& description) override;
	virtual std::unique_ptr<PhysicsSliderJoint> CreateSliderJoint(const PhysicsSliderJointDescription& description) override;
	virtual std::unique_ptr<PhysicsBallJoint> CreateBallJoint(const PhysicsBallJointDescription& description) override;
	virtual std::unique_ptr<PhysicsDistanceJoint> CreateDistanceJoint(const PhysicsDistanceJointDescription& description) override;

	virtual std::unique_ptr<PhysicsJoint> CreateJoint(const PhysicsJointState& state, PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData) override;

public: // queries
	virtual std::optional<PhysicsRaycastHit> Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;
	virtual std::vector<PhysicsRaycastHit> RaycastAll(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;
	virtual std::optional<PhysicsRaycastHit> SphereCast(const DirectX::XMFLOAT3& origin, float radius, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;

	virtual std::optional<PhysicsRaycastHit> ShapeCast(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;
	virtual std::vector<PhysicsRaycastHit> ShapeCastAll(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const override;

	virtual std::vector<PhysicsBody*> OverlapShape(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const override;
	virtual std::vector<PhysicsPenetration> GetPenetrations(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const override;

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

	std::vector<physx::PxActor*> GetActors() const;

	// parts of the shape of a query with poses in the world, throws for meshes
	std::vector<PhysXShapePart> GetQueryParts(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) const;

	// nearest hit of all parts, position is the point of hits which start inside
	std::optional<PhysicsRaycastHit> Cast(const std::vector<PhysXShapePart>& parts, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const;

	std::vector<physx::PxOverlapHit> OverlapPart(const PhysXShapePart& part, const PhysicsQueryFilter& filter) const;

	std::vector<PhysicsBody*> Overlap(const std::vector<PhysXShapePart>& parts, const PhysicsQueryFilter& filter) const;

private:
	static constexpr unsigned int layerCount = 32;

	// the scene uses the dispatcher, both need the foundation
	std::shared_ptr<PhysXFoundation> m_foundation;
	std::unique_ptr<PhysXDispatcher> m_dispatcher;
	std::unique_ptr<PhysXEvents> m_events; // the scene calls it
	std::unique_ptr<PhysXHeightFieldContacts> m_heightFieldContacts; // same
	std::uint64_t m_nextBodyId = 0;
	std::uint64_t m_nextJointId = 0;
	std::map<std::uint64_t, PhysXBody*> m_restingBodies; // see PhysXBody::RestoreSleep
	std::unique_ptr<physx::PxScene, Releaser> m_scene;

	std::map<std::pair<float, float>, physx::PxMaterial*> m_materials; // key: friction, restitution
	std::shared_ptr<PhysXGeometry> m_geometry; // shared with the cookers

	physx::PxU32 m_layerMasks[layerCount] = {};

	float m_fixedTimestep = 0.0f;
	float m_accumulator = 0.0f;
	unsigned int m_maxStepsPerUpdate = 0;
};
