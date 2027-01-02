#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsJoint.h"
#include "Physics/PhysicsTypes.h"
#include "Physics/PhysicsWorld.h"

#include <physx/PxPhysicsAPI.h>

#include <deque>
#include <set>
#include <variant>

class PhysXBody;
class PhysXJoint;

// internal to the PhysX backend
// keeps which bodies touch, and the events about it which wait for delivery
class PhysXEvents : public physx::PxSimulationEventCallback
{
public:
	PhysXEvents() = default;
	PhysXEvents(const PhysXEvents&) = delete;
	PhysXEvents& operator=(const PhysXEvents&) = delete;

public:
	void SetTriggerHandler(std::function<void(const PhysicsTriggerEvent&)> handler);
	void SetContactHandler(std::function<void(const PhysicsContactEvent&)> handler);
	void SetJointBreakHandler(std::function<void(PhysicsJoint&)> handler);
	void SetObserver(PhysicsEventObserver* observer) { m_pObserver = observer; }

public: // used by the world, its bodies and joints
	// has to be called when the pairs were filtered again, PhysX then forgets touches without reporting them as lost
	void Refilter();

	// turns what PhysX reported during the step into events
	void EndStep();

	// calls the handlers for all waiting events, also for those which they cause
	void Deliver();

	bool IsDelivering() const;

	// has to be called before the body is gone
	void RemoveBody(PhysXBody& body);

	// same for joints, drops the waiting event about it
	void RemoveJoint(PhysXJoint& joint);

	// same for the pairs of one body
	void Refilter(const PhysXBody& body);

public: // PxSimulationEventCallback
	virtual void onContact(const physx::PxContactPairHeader& pairHeader, const physx::PxContactPair* pairs, physx::PxU32 nbPairs) override;
	virtual void onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count) override;

	virtual void onConstraintBreak(physx::PxConstraintInfo* constraints, physx::PxU32 count) override;
	virtual void onWake(physx::PxActor**, physx::PxU32) override {}
	virtual void onSleep(physx::PxActor**, physx::PxU32) override {}
	virtual void onAdvance(const physx::PxRigidBody* const*, const physx::PxTransform*, const physx::PxU32) override {}

private:
	// a new kind of event needs a type here, GetBodies and a handler for it in Deliver
	struct JointBreakEvent
	{
		PhysXJoint* joint = nullptr; // not owned, null when it was destroyed or detached
	};

	using Event = std::variant<PhysicsTriggerEvent, PhysicsContactEvent, JointBreakEvent>;

	using PairKey = std::pair<std::uint64_t, std::uint64_t>; // ids of bodies, the lower one first
	using ShapePair = std::pair<const physx::PxShape*, const physx::PxShape*>; // in the order of the bodies

	// bodies with at least one pair of touching shapes, or reports about them in this step
	struct Pair
	{
		PhysXBody* bodyA = nullptr;
		PhysXBody* bodyB = nullptr;
		std::set<ShapePair> shapes; // only searched, never listed, so the order of pointers does not matter
	};

	// what was reported about a pair in this step
	struct Change
	{
		std::map<ShapePair, int> shapes; // found minus lost, reports may come in any order

		// sums over the contact points of new touches
		physx::PxVec3 pointSum = physx::PxVec3(0.0f);
		physx::PxVec3 weightedPointSum = physx::PxVec3(0.0f);
		physx::PxVec3 normalSum = physx::PxVec3(0.0f);
		physx::PxVec3 weightedNormalSum = physx::PxVec3(0.0f);
		float impulse = 0.0f;
		unsigned int pointCount = 0;
	};

private:
	// adds the pair when it is new, shapes are put in the order of the bodies
	Change& Report(const physx::PxActor& actor0, const physx::PxShape* shape0, const physx::PxActor& actor1, const physx::PxShape* shape1, int direction);

	void AddEvent(const Pair& pair, bool hasStarted, const Change* pChange);

	// PhysX reports a new touch within the contact offset, where the step only slows the bodies down
	// enough not to pass the surface. This is the impulse which the next step still needs to stop them
	static float GetRemainingImpulse(const Pair& pair, const physx::PxVec3& point, const physx::PxVec3& normal);

	static std::pair<PhysicsBody*&, PhysicsBody*&> GetBodies(Event& event);

private:
	std::map<PairKey, Pair> m_pairs;
	std::set<PairKey> m_reversedKeys; // to find the pairs of the second body
	std::map<PairKey, Change> m_changes;
	std::deque<Event> m_events;
	std::vector<PhysXJoint*> m_brokenJoints; // in this step
	std::set<std::uint64_t> m_refilteredBodies;

	// shared, so a handler which replaces itself stays alive until it returns
	std::shared_ptr<std::function<void(const PhysicsTriggerEvent&)>> m_triggerHandler;
	std::shared_ptr<std::function<void(const PhysicsContactEvent&)>> m_contactHandler;
	std::shared_ptr<std::function<void(PhysicsJoint&)>> m_jointBreakHandler;

	PhysicsEventObserver* m_pObserver = nullptr;
	Event* m_pCurrent = nullptr; // being delivered, its pointers are cleared like those of the waiting ones

	std::vector<physx::PxContactPairPoint> m_contactPoints;
	bool m_isDelivering = false;
	bool m_isRefiltered = false;
};
