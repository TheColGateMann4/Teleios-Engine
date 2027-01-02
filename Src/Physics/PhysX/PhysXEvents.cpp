#include "PhysXEvents.h"
#include "Physics/PhysX/PhysXBody.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXJoint.h"

#include <algorithm>
#include <limits>

using PhysXConversions::FromPx;
using PhysXConversions::ToPx;

namespace
{
	template<class Function>
	std::shared_ptr<Function> MakeHandler(Function function)
	{
		return function ? std::make_shared<Function>(std::move(function)) : nullptr;
	}
}

void PhysXEvents::SetTriggerHandler(std::function<void(const PhysicsTriggerEvent&)> handler)
{
	m_triggerHandler = MakeHandler(std::move(handler));
}

void PhysXEvents::SetContactHandler(std::function<void(const PhysicsContactEvent&)> handler)
{
	m_contactHandler = MakeHandler(std::move(handler));
}

void PhysXEvents::SetJointBreakHandler(std::function<void(PhysicsJoint&)> handler)
{
	m_jointBreakHandler = MakeHandler(std::move(handler));
}

void PhysXEvents::Refilter()
{
	m_isRefiltered = true;
}

void PhysXEvents::Refilter(const PhysXBody& body)
{
	m_refilteredBodies.insert(body.GetId());
}

void PhysXEvents::EndStep()
{
	const auto wasRefiltered = [this](const PairKey& key)
		{
			return m_isRefiltered || m_refilteredBodies.contains(key.first) || m_refilteredBodies.contains(key.second);
		};

	// every pair which still touches was found again, all other ones are gone
	if (m_isRefiltered || !m_refilteredBodies.empty())
		for (const auto& [key, pair] : m_pairs)
			if (wasRefiltered(key))
				m_changes.try_emplace(key);

	// ordered by the ids of the bodies, so events come in the same order in every run
	for (const auto& [key, change] : m_changes)
	{
		const auto found = m_pairs.find(key);

		if (found == m_pairs.end())
			continue;

		Pair& pair = found->second;
		const bool wasTouching = !pair.shapes.empty();

		if (wasRefiltered(key))
			pair.shapes.clear();

		for (const auto& [shapes, balance] : change.shapes)
		{
			if (balance > 0)
				pair.shapes.insert(shapes);
			else if (balance < 0)
				pair.shapes.erase(shapes);
		}

		const bool isTouching = !pair.shapes.empty();

		if (wasTouching != isTouching)
			AddEvent(pair, isTouching, &change);

		if (!isTouching)
		{
			m_reversedKeys.erase({ key.second, key.first });
			m_pairs.erase(found);
		}
	}

	m_changes.clear();
	m_isRefiltered = false;
	m_refilteredBodies.clear();

	// in the order of creation, as the other events
	std::sort(m_brokenJoints.begin(), m_brokenJoints.end(), [](const PhysXJoint* a, const PhysXJoint* b) { return a->GetId() < b->GetId(); });

	for (PhysXJoint* pJoint : m_brokenJoints)
	{
		pJoint->ApplyBreak();
		m_events.push_back(JointBreakEvent{ pJoint });
	}

	m_brokenJoints.clear();
}

void PhysXEvents::Deliver()
{
	// also reset when a handler throws
	const auto reset = [](bool* pFlag) { *pFlag = false; };
	const std::unique_ptr<bool, decltype(reset)> scope(&m_isDelivering, reset);

	const auto clear = [](Event** ppEvent) { *ppEvent = nullptr; };
	const std::unique_ptr<Event*, decltype(clear)> currentScope(&m_pCurrent, clear);

	m_isDelivering = true;

	while (!m_events.empty())
	{
		// taken out first, so a handler which throws does not get it again
		Event event = m_events.front();
		m_events.pop_front();

		if (const JointBreakEvent* pBreak = std::get_if<JointBreakEvent>(&event))
		{
			if (const auto handler = m_jointBreakHandler; handler && pBreak->joint != nullptr)
				(*handler)(pBreak->joint->GetInterface());

			continue;
		}

		const auto [pFirst, pSecond] = GetBodies(event);

		// nobody is left to tell it to
		if (pFirst == nullptr && pSecond == nullptr)
			continue;

		// the handler gets a copy, and bodies which it destroys are cleared from what the observer gets
		m_pCurrent = &event;

		if (const PhysicsTriggerEvent* pTrigger = std::get_if<PhysicsTriggerEvent>(&event))
		{
			if (const auto handler = m_triggerHandler)
				(*handler)(PhysicsTriggerEvent(*pTrigger));

			if (m_pObserver != nullptr)
				m_pObserver->OnTrigger(*pTrigger);
		}
		else if (const PhysicsContactEvent* pContact = std::get_if<PhysicsContactEvent>(&event))
		{
			if (const auto handler = m_contactHandler)
				(*handler)(PhysicsContactEvent(*pContact));

			if (m_pObserver != nullptr)
				m_pObserver->OnContact(*pContact);
		}

		m_pCurrent = nullptr;
	}
}

bool PhysXEvents::IsDelivering() const
{
	return m_isDelivering;
}

void PhysXEvents::RemoveBody(PhysXBody& body)
{
	const std::uint64_t id = body.GetId();

	// pairs in which it is the first and the second body, in the order of the other one's id
	std::vector<PairKey> keys;

	for (auto it = m_reversedKeys.lower_bound({ id, 0 }); it != m_reversedKeys.end() && it->first == id; ++it)
		keys.push_back({ it->second, it->first });

	for (auto it = m_pairs.lower_bound({ id, 0 }); it != m_pairs.end() && it->first.first == id; ++it)
		keys.push_back(it->first);

	for (const PairKey& key : keys)
	{
		const auto found = m_pairs.find(key);

		if (!found->second.shapes.empty())
			AddEvent(found->second, false, nullptr);

		m_reversedKeys.erase({ key.second, key.first });
		m_pairs.erase(found);
	}

	// no waiting event may keep a pointer to it
	const auto forget = [&body](Event& event)
	{
		if (std::holds_alternative<JointBreakEvent>(event))
			return;

		const auto [pFirst, pSecond] = GetBodies(event);

		if (pFirst == &body)
			pFirst = nullptr;

		if (pSecond == &body)
			pSecond = nullptr;
	};

	for (Event& event : m_events)
		forget(event);

	if (m_pCurrent != nullptr)
		forget(*m_pCurrent);
}

void PhysXEvents::RemoveJoint(PhysXJoint& joint)
{
	for (Event& event : m_events)
		if (JointBreakEvent* pBreak = std::get_if<JointBreakEvent>(&event); pBreak != nullptr && pBreak->joint == &joint)
			pBreak->joint = nullptr;
}

void PhysXEvents::onConstraintBreak(physx::PxConstraintInfo* constraints, physx::PxU32 count)
{
	for (physx::PxU32 i = 0; i < count; i++)
	{
		if (constraints[i].type != physx::PxConstraintExtIDs::eJOINT)
			continue;

		// userData of every joint points at its PhysXJoint
		PhysXJoint* pJoint = static_cast<PhysXJoint*>(static_cast<physx::PxJoint*>(constraints[i].externalReference)->userData);

		pJoint->MarkBroken();
		m_brokenJoints.push_back(pJoint);
	}
}

void PhysXEvents::onContact(const physx::PxContactPairHeader& pairHeader, const physx::PxContactPair* pairs, physx::PxU32 nbPairs)
{
	// destroyed bodies were handled when they were destroyed, and their actors are gone
	if (pairHeader.flags & (physx::PxContactPairHeaderFlag::eREMOVED_ACTOR_0 | physx::PxContactPairHeaderFlag::eREMOVED_ACTOR_1))
		return;

	for (physx::PxU32 i = 0; i < nbPairs; i++)
	{
		const physx::PxContactPair& pair = pairs[i];

		if (pair.flags & (physx::PxContactPairFlag::eREMOVED_SHAPE_0 | physx::PxContactPairFlag::eREMOVED_SHAPE_1))
			continue;

		if (pair.events & physx::PxPairFlag::eNOTIFY_TOUCH_LOST)
			Report(*pairHeader.actors[0], pair.shapes[0], *pairHeader.actors[1], pair.shapes[1], -1);

		if (!(pair.events & physx::PxPairFlag::eNOTIFY_TOUCH_FOUND))
			continue;

		Change& change = Report(*pairHeader.actors[0], pair.shapes[0], *pairHeader.actors[1], pair.shapes[1], 1);

		// PhysX normals point to the first actor, ours to the body which was created first
		const bool isSwapped = static_cast<PhysXBody*>(pairHeader.actors[0]->userData)->GetId() > static_cast<PhysXBody*>(pairHeader.actors[1]->userData)->GetId();

		m_contactPoints.resize(pair.contactCount);
		const physx::PxU32 pointCount = pair.extractContacts(m_contactPoints.data(), static_cast<physx::PxU32>(m_contactPoints.size()));

		for (physx::PxU32 point = 0; point < pointCount; point++)
		{
			const physx::PxContactPairPoint& contact = m_contactPoints[point];
			const physx::PxVec3 normal = isSwapped ? -contact.normal : contact.normal;
			const float impulse = contact.impulse.magnitude();

			change.pointSum += contact.position;
			change.weightedPointSum += contact.position * impulse;
			change.normalSum += normal;
			change.weightedNormalSum += normal * impulse;
			change.impulse += impulse;
			change.pointCount++;
		}
	}
}

void PhysXEvents::onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count)
{
	for (physx::PxU32 i = 0; i < count; i++)
	{
		const physx::PxTriggerPair& pair = pairs[i];

		if (pair.flags & (physx::PxTriggerPairFlag::eREMOVED_SHAPE_TRIGGER | physx::PxTriggerPairFlag::eREMOVED_SHAPE_OTHER))
			continue;

		const int direction = pair.status == physx::PxPairFlag::eNOTIFY_TOUCH_LOST ? -1 : 1;

		Report(*pair.triggerActor, pair.triggerShape, *pair.otherActor, pair.otherShape, direction);
	}
}

PhysXEvents::Change& PhysXEvents::Report(const physx::PxActor& actor0, const physx::PxShape* shape0, const physx::PxActor& actor1, const physx::PxShape* shape1, int direction)
{
	// userData of every actor points at its body
	PhysXBody* pBodyA = static_cast<PhysXBody*>(actor0.userData);
	PhysXBody* pBodyB = static_cast<PhysXBody*>(actor1.userData);

	if (pBodyA->GetId() > pBodyB->GetId())
	{
		std::swap(pBodyA, pBodyB);
		std::swap(shape0, shape1);
	}

	const PairKey key = { pBodyA->GetId(), pBodyB->GetId() };

	m_pairs.try_emplace(key, Pair{ pBodyA, pBodyB });
	m_reversedKeys.insert({ key.second, key.first });

	Change& change = m_changes[key];
	change.shapes[{ shape0, shape1 }] += direction;

	return change;
}

void PhysXEvents::AddEvent(const Pair& pair, bool hasStarted, const Change* pChange)
{
	if (pair.bodyA->IsTrigger() || pair.bodyB->IsTrigger())
	{
		PhysXBody* pTrigger = pair.bodyA->IsTrigger() ? pair.bodyA : pair.bodyB;
		PhysXBody* pOther = pTrigger == pair.bodyA ? pair.bodyB : pair.bodyA;

		m_events.push_back(PhysicsTriggerEvent{ pTrigger, pOther, pTrigger->GetUserData(), pOther->GetUserData(), hasStarted });

		return;
	}

	PhysicsContactEvent event{ pair.bodyA, pair.bodyB, pair.bodyA->GetUserData(), pair.bodyB->GetUserData(), hasStarted };

	if (hasStarted && pChange != nullptr && pChange->pointCount > 0)
	{
		const bool isWeighted = pChange->impulse > std::numeric_limits<float>::min();

		event.point = FromPx(isWeighted ? pChange->weightedPointSum / pChange->impulse : pChange->pointSum / static_cast<float>(pChange->pointCount));

		physx::PxVec3 normal = isWeighted ? pChange->weightedNormalSum : pChange->normalSum;
		normal.normalizeSafe();

		event.normal = FromPx(normal);
		event.impulse = pChange->impulse + GetRemainingImpulse(pair, ToPx(event.point), normal);
	}

	m_events.push_back(event);
}

float PhysXEvents::GetRemainingImpulse(const Pair& pair, const physx::PxVec3& point, const physx::PxVec3& normal)
{
	// velocity of A relative to B along the normal, and how much of it an impulse of 1 takes away
	float velocity = 0.0f;
	float response = 0.0f;

	for (const auto& [pBody, sign] : { std::pair{ pair.bodyA, 1.0f }, std::pair{ pair.bodyB, -1.0f } })
	{
		const physx::PxRigidDynamic* pActor = pBody->GetRigidDynamicIfAny();

		if (pActor == nullptr)
			continue;

		velocity += sign * physx::PxRigidBodyExt::getVelocityAtPos(*pActor, point).dot(normal);

		if (pActor->getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC)
			continue;

		const physx::PxTransform pose = pActor->getGlobalPose();

		physx::PxVec3 linear;
		physx::PxVec3 angular;
		physx::PxRigidBodyExt::computeVelocityDeltaFromImpulse(*pActor, pose, point, normal * sign, 1.0f, 1.0f, linear, angular);

		const physx::PxVec3 arm = point - pose.transform(pActor->getCMassLocalPose().p);

		response += sign * (linear + angular.cross(arm)).dot(normal);
	}

	// bodies which move apart need nothing
	return velocity < 0.0f && response > 0.0f ? -velocity / response : 0.0f;
}

std::pair<PhysicsBody*&, PhysicsBody*&> PhysXEvents::GetBodies(Event& event)
{
	if (PhysicsTriggerEvent* pTrigger = std::get_if<PhysicsTriggerEvent>(&event))
		return { pTrigger->trigger, pTrigger->other };

	PhysicsContactEvent& contact = std::get<PhysicsContactEvent>(event);

	return { contact.bodyA, contact.bodyB };
}
