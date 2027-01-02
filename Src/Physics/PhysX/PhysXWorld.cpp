#include "PhysXWorld.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXBody.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXDispatcher.h"
#include "Physics/PhysX/PhysXEvents.h"
#include "Physics/PhysX/PhysXFoundation.h"
#include "Physics/PhysX/PhysXGeometry.h"
#include "Physics/PhysX/PhysXHeightFieldContacts.h"
#include "Physics/PhysX/PhysXJoint.h"

#include <algorithm>
#include <set>
#include <unordered_set>

using PhysXConversions::CheckSize;
using PhysXConversions::FromPx;
using PhysXConversions::ToBoxGeometry;
using PhysXConversions::ToDirection;
using PhysXConversions::ToDistance;
using PhysXConversions::ToPx;

namespace
{
	// constantBlock holds one mask of colliding layers for every layer
	// layer index of shape is in word0, word1 is set for bodies which report contacts, word3 for height fields
	physx::PxFilterFlags FilterShader(
		physx::PxFilterObjectAttributes attributes0, physx::PxFilterData filterData0,
		physx::PxFilterObjectAttributes attributes1, physx::PxFilterData filterData1,
		physx::PxPairFlags& pairFlags, const void* constantBlock, physx::PxU32 constantBlockSize)
	{
		const physx::PxU32* layerMasks = static_cast<const physx::PxU32*>(constantBlock);

		if ((layerMasks[filterData0.word0] & (1u << filterData1.word0)) == 0)
			return physx::PxFilterFlag::eSUPPRESS;

		const bool isTrigger0 = physx::PxFilterObjectIsTrigger(attributes0);
		const bool isTrigger1 = physx::PxFilterObjectIsTrigger(attributes1);

		if (isTrigger0 && isTrigger1)
			return physx::PxFilterFlag::eSUPPRESS;

		if (isTrigger0 || isTrigger1)
		{
			pairFlags = physx::PxPairFlag::eTRIGGER_DEFAULT;

			return physx::PxFilterFlag::eDEFAULT;
		}

		pairFlags = physx::PxPairFlag::eCONTACT_DEFAULT;

		if (filterData0.word3 != 0 || filterData1.word3 != 0)
			pairFlags |= physx::PxPairFlag::eMODIFY_CONTACTS;

		if (filterData0.word1 != 0 || filterData1.word1 != 0)
			pairFlags |= physx::PxPairFlag::eNOTIFY_TOUCH_FOUND | physx::PxPairFlag::eNOTIFY_TOUCH_LOST | physx::PxPairFlag::eNOTIFY_CONTACT_POINTS;

		return physx::PxFilterFlag::eDEFAULT;
	}

	// userData of every actor points at its body
	PhysXBody* GetBody(const physx::PxActor* actor)
	{
		return static_cast<PhysXBody*>(actor->userData);
	}

	// shapes keep layer in word0, trigger flag in word1 and part index in word2 of their query filter data
	class QueryFilterCallback : public physx::PxQueryFilterCallback
	{
	public:
		QueryFilterCallback(const PhysicsQueryFilter& filter, physx::PxQueryHitType::Enum hitType)
			:
			m_filter(filter),
			m_hitType(hitType)
		{

		}

	public:
		virtual physx::PxQueryHitType::Enum preFilter(const physx::PxFilterData&, const physx::PxShape* shape, const physx::PxRigidActor* actor, physx::PxHitFlags&) override
		{
			if (m_filter.ignoredBody != nullptr && GetBody(actor) == m_filter.ignoredBody)
				return physx::PxQueryHitType::eNONE;

			const physx::PxFilterData shapeData = shape->getQueryFilterData();

			if ((m_filter.layerMask & (1u << shapeData.word0)) == 0)
				return physx::PxQueryHitType::eNONE;

			if (shapeData.word1 != 0 && !m_filter.includeTriggers)
				return physx::PxQueryHitType::eNONE;

			return m_hitType;
		}

		virtual physx::PxQueryHitType::Enum postFilter(const physx::PxFilterData&, const physx::PxQueryHit&, const physx::PxShape*, const physx::PxRigidActor*) override
		{
			return m_hitType;
		}

	private:
		PhysicsQueryFilter m_filter;
		physx::PxQueryHitType::Enum m_hitType;
	};

	// gathers any number of touching hits
	template<class HitType>
	class HitCollector : public physx::PxHitCallback<HitType>
	{
	public:
		HitCollector()
			:
			physx::PxHitCallback<HitType>(m_buffer, static_cast<physx::PxU32>(std::size(m_buffer)))
		{

		}

	public:
		virtual physx::PxAgain processTouches(const HitType* buffer, physx::PxU32 count) override
		{
			hits.insert(hits.end(), buffer, buffer + count);

			return true;
		}

	public:
		std::vector<HitType> hits;

	private:
		HitType m_buffer[32];
	};

	physx::PxQueryFilterData GetQueryFilterData(bool gatherAll)
	{
		physx::PxQueryFilterData filterData;
		filterData.flags = physx::PxQueryFlag::eSTATIC | physx::PxQueryFlag::eDYNAMIC | physx::PxQueryFlag::ePREFILTER;

		if (gatherAll)
			filterData.flags |= physx::PxQueryFlag::eNO_BLOCK;

		return filterData;
	}

	template<class HitType>
	PhysicsRaycastHit GetHit(const HitType& hit)
	{
		return { GetBody(hit.actor), FromPx(hit.position), FromPx(hit.normal), hit.distance, hit.shape->getQueryFilterData().word2 };
	}

	PhysicsRaycastHit GetSweepHit(const physx::PxSweepHit& sweepHit, const DirectX::XMFLOAT3& origin)
	{
		PhysicsRaycastHit hit = GetHit(sweepHit);

		// PhysX does not provide a position for initial overlaps
		if (sweepHit.hadInitialOverlap())
			hit.point = origin;

		return hit;
	}

	// sorts by distance and leaves only the nearest hit of each body
	void KeepNearestHits(std::vector<PhysicsRaycastHit>& hits)
	{
		std::stable_sort(hits.begin(), hits.end(), [](const PhysicsRaycastHit& a, const PhysicsRaycastHit& b) { return a.distance < b.distance; });

		std::unordered_set<const PhysicsBody*> listed;
		std::erase_if(hits, [&](const PhysicsRaycastHit& hit) { return !listed.insert(hit.body).second; });
	}

	PhysXShapePart MakeQueryPart(const physx::PxGeometry& geometry, const physx::PxTransform& pose)
	{
		PhysXShapePart part;
		part.geometry.storeAny(geometry);
		part.pose = pose;

		return part;
	}
}

PhysXWorld::PhysXWorld(const PhysicsWorldOptions& options)
{
	THROW_INTERNAL_ERROR_IF("Fixed timestep has to be positive", !(options.GetFixedTimestep() > 0.0f) || !std::isfinite(options.GetFixedTimestep()));
	THROW_INTERNAL_ERROR_IF("Max steps per update has to be positive", options.GetMaxStepsPerUpdate() == 0);

	m_fixedTimestep = options.GetFixedTimestep();
	m_maxStepsPerUpdate = options.GetMaxStepsPerUpdate();

	std::fill(std::begin(m_layerMasks), std::end(m_layerMasks), 0xFFFFFFFF);

	m_foundation = PhysXFoundation::GetShared();
	m_geometry = std::make_shared<PhysXGeometry>(m_foundation);

	m_dispatcher = std::make_unique<PhysXDispatcher>(options.GetWorkerThreadCount());

	m_events = std::make_unique<PhysXEvents>();
	m_heightFieldContacts = std::make_unique<PhysXHeightFieldContacts>();

	physx::PxSceneDesc sceneDescription(m_foundation->GetPhysics().getTolerancesScale());
	sceneDescription.gravity = ToPx(options.GetGravity());
	sceneDescription.cpuDispatcher = m_dispatcher.get();
	sceneDescription.filterShader = FilterShader;
	sceneDescription.filterShaderData = m_layerMasks;
	sceneDescription.filterShaderDataSize = sizeof(m_layerMasks);
	sceneDescription.simulationEventCallback = m_events.get();
	sceneDescription.contactModifyCallback = m_heightFieldContacts.get();
	sceneDescription.solverType = options.GetSolver() == PhysicsSolver::TemporalGaussSeidel ? physx::PxSolverType::eTGS : physx::PxSolverType::ePGS;

	m_scene.reset(m_foundation->GetPhysics().createScene(sceneDescription));

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create physics scene", m_scene == nullptr);
}

PhysXWorld::~PhysXWorld()
{
	// bodies can outlive the world, their actors use materials and belong to the scene
	const physx::PxActorTypeFlags types = physx::PxActorTypeFlag::eRIGID_STATIC | physx::PxActorTypeFlag::eRIGID_DYNAMIC;

	physx::PxActor* actors[64] = {};

	// releasing an actor removes it from the scene, so this reads from the start every time. Nothing here may throw
	while (const physx::PxU32 count = m_scene->getActors(types, actors, static_cast<physx::PxU32>(std::size(actors))))
		for (physx::PxU32 i = 0; i < count; i++)
			GetBody(actors[i])->Detach();

	for (auto& [key, pMaterial] : m_materials)
		pMaterial->release();
}

void PhysXWorld::Update(float deltaTime, const std::function<void(float)>& onFixedStep)
{
	THROW_OBJECT_STATE_ERROR_IF("Physics world can't be updated from an event handler", m_events->IsDelivering());
	THROW_INTERNAL_ERROR_IF("Delta time has to be zero or positive", !(deltaTime >= 0.0f) || !std::isfinite(deltaTime));

	m_accumulator += deltaTime;

	for (unsigned int step = 0; step < m_maxStepsPerUpdate && m_accumulator >= m_fixedTimestep; step++)
	{
		if (onFixedStep)
			onFixedStep(m_fixedTimestep);

		for (const auto& [id, pBody] : m_restingBodies)
			pBody->PrepareSleepStep(m_fixedTimestep);

		m_scene->simulate(m_fixedTimestep);
		m_dispatcher->RunUntilDone();
		m_scene->fetchResults(true);
		m_events->EndStep();

		for (const auto& [id, pBody] : m_restingBodies)
			pBody->FinishSleepStep();

		m_restingBodies.clear();
		m_foundation->ThrowIfErrorsReported();

		m_accumulator -= m_fixedTimestep;

		// handlers may change the scene, which is possible again after fetchResults
		m_events->Deliver();
	}

	if (m_accumulator >= m_fixedTimestep)
		m_accumulator = std::fmod(m_accumulator, m_fixedTimestep);
}

float PhysXWorld::GetInterpolationAlpha() const
{
	// whole steps can be left over after an event handler has thrown
	return std::min(m_accumulator / m_fixedTimestep, std::nextafter(1.0f, 0.0f));
}

void PhysXWorld::SetLayerCollision(unsigned int layerA, unsigned int layerB, bool enabled)
{
	THROW_INTERNAL_ERROR_IF("Physics layer has to be in range from 0 to 31", layerA >= layerCount || layerB >= layerCount);

	if (enabled)
	{
		m_layerMasks[layerA] |= 1u << layerB;
		m_layerMasks[layerB] |= 1u << layerA;
	}
	else
	{
		m_layerMasks[layerA] &= ~(1u << layerB);
		m_layerMasks[layerB] &= ~(1u << layerA);
	}

	m_scene->setFilterShaderData(m_layerMasks, sizeof(m_layerMasks));
	m_events->Refilter();

	// existing pairs have to be filtered again, and sleeping bodies woken up to notice it
	for (physx::PxActor* pActor : GetActors())
	{
		m_scene->resetFiltering(*pActor);

		if (physx::PxRigidDynamic* pRigidDynamic = pActor->is<physx::PxRigidDynamic>())
			if (!(pRigidDynamic->getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC))
				pRigidDynamic->wakeUp();
	}

	m_foundation->ThrowIfErrorsReported();
}

void PhysXWorld::SetTriggerHandler(std::function<void(const PhysicsTriggerEvent&)> handler)
{
	m_events->SetTriggerHandler(std::move(handler));
}

void PhysXWorld::SetContactHandler(std::function<void(const PhysicsContactEvent&)> handler)
{
	m_events->SetContactHandler(std::move(handler));
}

void PhysXWorld::SetEventObserver(PhysicsEventObserver* observer)
{
	m_events->SetObserver(observer);
}

void PhysXWorld::SetJointBreakHandler(std::function<void(PhysicsJoint&)> handler)
{
	m_events->SetJointBreakHandler(std::move(handler));
}

std::unique_ptr<PhysicsFixedJoint> PhysXWorld::CreateFixedJoint(const PhysicsFixedJointDescription& description)
{
	return std::make_unique<PhysXFixedJoint>(m_foundation, *m_events, m_nextJointId++, description);
}

std::unique_ptr<PhysicsHingeJoint> PhysXWorld::CreateHingeJoint(const PhysicsHingeJointDescription& description)
{
	return std::make_unique<PhysXHingeJoint>(m_foundation, *m_events, m_nextJointId++, description);
}

std::unique_ptr<PhysicsSliderJoint> PhysXWorld::CreateSliderJoint(const PhysicsSliderJointDescription& description)
{
	return std::make_unique<PhysXSliderJoint>(m_foundation, *m_events, m_nextJointId++, description);
}

std::unique_ptr<PhysicsBallJoint> PhysXWorld::CreateBallJoint(const PhysicsBallJointDescription& description)
{
	return std::make_unique<PhysXBallJoint>(m_foundation, *m_events, m_nextJointId++, description);
}

std::unique_ptr<PhysicsDistanceJoint> PhysXWorld::CreateDistanceJoint(const PhysicsDistanceJointDescription& description)
{
	return std::make_unique<PhysXDistanceJoint>(m_foundation, *m_events, m_nextJointId++, description);
}

std::unique_ptr<PhysicsJoint> PhysXWorld::CreateJoint(const PhysicsJointState& state, PhysicsBody* bodyA, PhysicsBody* bodyB, void* userData)
{
	THROW_INTERNAL_ERROR_IF("A broken physics joint can't be created", state.isBroken);

	const auto create = [&]<class Joint>() -> std::unique_ptr<PhysicsJoint>
		{
			return std::make_unique<Joint>(m_foundation, *m_events, m_nextJointId++, state, bodyA, bodyB, userData);
		};

	switch (state.type)
	{
		case PhysicsJointType::Fixed:
			return create.template operator()<PhysXFixedJoint>();

		case PhysicsJointType::Hinge:
			return create.template operator()<PhysXHingeJoint>();

		case PhysicsJointType::Slider:
			return create.template operator()<PhysXSliderJoint>();

		case PhysicsJointType::Ball:
			return create.template operator()<PhysXBallJoint>();

		case PhysicsJointType::Distance:
			return create.template operator()<PhysXDistanceJoint>();

		default:
			THROW_INTERNAL_ERROR("Unknown physics joint type");
	}
}

std::unique_ptr<PhysicsBody> PhysXWorld::CreateBody(const PhysicsBodyDescription& description)
{
	physx::PxPhysics& physics = m_foundation->GetPhysics();

	THROW_INTERNAL_ERROR_IF("Physics body description has no shape", description.shape == nullptr);

	const PhysicsShape& shape = *description.shape;
	const bool isStatic = description.motionType == PhysicsMotionType::Static;

	THROW_INTERNAL_ERROR_IF("Physics layer has to be in range from 0 to 31", description.layer >= layerCount);
	THROW_INTERNAL_ERROR_IF("Mass of physics body has to be positive", !isStatic && (!(description.mass > 0.0f) || !std::isfinite(description.mass)));

	const std::vector<PhysXShapePart> parts = m_geometry->GetParts(shape);

	const auto hasPart = [&parts](physx::PxGeometryType::Enum type)
		{
			return std::any_of(parts.begin(), parts.end(), [type](const PhysXShapePart& part) { return part.geometry.getType() == type; });
		};

	const bool hasTriangleMesh = hasPart(physx::PxGeometryType::eTRIANGLEMESH);
	const bool hasHeightField = hasPart(physx::PxGeometryType::eHEIGHTFIELD);
	const bool isDynamic = description.motionType == PhysicsMotionType::Dynamic;

	THROW_INTERNAL_ERROR_IF("Dynamic physics body can't have a triangle mesh, only static and kinematic ones", hasTriangleMesh && isDynamic);
	THROW_INTERNAL_ERROR_IF("Dynamic physics body can't have a height field, only static and kinematic ones", hasHeightField && isDynamic);
	THROW_INTERNAL_ERROR_IF("Trigger can't have a triangle mesh", hasTriangleMesh && description.isTrigger);
	THROW_INTERNAL_ERROR_IF("Trigger can't have a height field", hasHeightField && description.isTrigger);

	if (!isStatic)
	{
		THROW_INTERNAL_ERROR_IF("Damping of physics body has to be zero or positive", !(description.linearDamping >= 0.0f) || !std::isfinite(description.linearDamping));
		THROW_INTERNAL_ERROR_IF("Damping of physics body has to be zero or positive", !(description.angularDamping >= 0.0f) || !std::isfinite(description.angularDamping));

		if (description.centerOfMass)
			ToPx(*description.centerOfMass); // throws when it is not finite
	}

	const physx::PxTransform pose = ToPx(description.position, description.rotation);

	// released automatically until a body takes it over
	std::unique_ptr<physx::PxRigidActor, Releaser> pActor;

	if (isStatic)
		pActor.reset(physics.createRigidStatic(pose));
	else
		pActor.reset(physics.createRigidDynamic(pose));

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create physics body", pActor == nullptr);

	physx::PxRigidDynamic* pRigidDynamic = pActor->is<physx::PxRigidDynamic>();

	// has to be set before shapes, PhysX takes triangle meshes and height fields only on kinematic bodies
	if (description.motionType == PhysicsMotionType::Kinematic)
		pRigidDynamic->setRigidBodyFlag(physx::PxRigidBodyFlag::eKINEMATIC, true);

	// shapes
	{
		physx::PxShapeFlags shapeFlags = physx::PxShapeFlag::eSCENE_QUERY_SHAPE | physx::PxShapeFlag::eVISUALIZATION;
		shapeFlags |= description.isTrigger ? physx::PxShapeFlag::eTRIGGER_SHAPE : physx::PxShapeFlag::eSIMULATION_SHAPE;

		for (physx::PxU32 partIndex = 0; partIndex < parts.size(); partIndex++)
		{
			const PhysXShapePart& part = parts[partIndex];
			physx::PxMaterial& material = GetMaterial(part.friction.value_or(description.friction), part.restitution.value_or(description.restitution));

			physx::PxShape* pShape = physx::PxRigidActorExt::createExclusiveShape(*pActor, part.geometry.any(), material, shapeFlags);

			if (pShape == nullptr)
			{
				m_foundation->ThrowIfErrorsReported();
				THROW_INTERNAL_ERROR("Failed to create physics shape");
			}

			pShape->setLocalPose(part.pose);
			const bool isHeightField = part.geometry.getType() == physx::PxGeometryType::eHEIGHTFIELD;
			pShape->setSimulationFilterData(physx::PxFilterData(description.layer, description.reportsContacts ? 1u : 0u, partIndex, isHeightField ? 1u : 0u));
			pShape->setQueryFilterData(physx::PxFilterData(description.layer, description.isTrigger ? 1u : 0u, partIndex, 0));
		}
	}

	if (pRigidDynamic != nullptr)
	{
		PhysXGeometry::UpdateMass(*pRigidDynamic, description.mass, description.centerOfMass);

		pRigidDynamic->setLinearDamping(description.linearDamping);
		pRigidDynamic->setAngularDamping(description.angularDamping);
		pRigidDynamic->setActorFlag(physx::PxActorFlag::eDISABLE_GRAVITY, !description.gravityEnabled);
		pRigidDynamic->setRigidDynamicLockFlags(PhysXConversions::ToPx(description.lockedAxes));

		// before PhysXBody, which keeps the sleep threshold
		if (description.sleepThreshold)
		{
			THROW_INTERNAL_ERROR_IF("Sleep threshold of physics body has to be zero or positive", !(*description.sleepThreshold >= 0.0f));
			pRigidDynamic->setSleepThreshold(*description.sleepThreshold);
		}

		if (description.maxDepenetrationVelocity)
		{
			THROW_INTERNAL_ERROR_IF("Depenetration velocity of physics body has to be positive", !(*description.maxDepenetrationVelocity > 0.0f));
			pRigidDynamic->setMaxDepenetrationVelocity(*description.maxDepenetrationVelocity);
		}
	}

	std::unique_ptr<PhysXBody> body = std::make_unique<PhysXBody>(m_foundation, m_geometry, *m_events, m_restingBodies, m_nextBodyId++, pActor.get(), description);
	physx::PxRigidActor* pAddedActor = pActor.release();

	m_scene->addActor(*pAddedActor);
	m_foundation->ThrowIfErrorsReported();

	return body;
}

std::optional<PhysicsRaycastHit> PhysXWorld::Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	physx::PxRaycastBuffer buffer;
	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eBLOCK);

	const bool hasHit = m_scene->raycast(ToPx(origin), ToDirection(direction), ToDistance(maxDistance, PX_MAX_F32), buffer, physx::PxHitFlag::eDEFAULT, GetQueryFilterData(false), &filterCallback);
	m_foundation->ThrowIfErrorsReported();

	if (!hasHit)
		return std::nullopt;

	return GetHit(buffer.block);
}

std::vector<PhysicsRaycastHit> PhysXWorld::RaycastAll(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	HitCollector<physx::PxRaycastHit> collector;
	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eTOUCH);

	m_scene->raycast(ToPx(origin), ToDirection(direction), ToDistance(maxDistance, PX_MAX_F32), collector, physx::PxHitFlag::eDEFAULT, GetQueryFilterData(true), &filterCallback);
	m_foundation->ThrowIfErrorsReported();

	std::vector<PhysicsRaycastHit> result;
	result.reserve(collector.hits.size());

	for (const physx::PxRaycastHit& hit : collector.hits)
		result.push_back(GetHit(hit));

	KeepNearestHits(result);

	return result;
}

std::optional<PhysicsRaycastHit> PhysXWorld::SphereCast(const DirectX::XMFLOAT3& origin, float radius, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	return Cast({ MakeQueryPart(physx::PxSphereGeometry(CheckSize(radius)), physx::PxTransform(ToPx(origin))) }, origin, direction, maxDistance, filter);
}

std::optional<PhysicsRaycastHit> PhysXWorld::ShapeCast(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	return Cast(GetQueryParts(shape, position, rotation), position, direction, maxDistance, filter);
}

std::vector<PhysicsRaycastHit> PhysXWorld::ShapeCastAll(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	const std::vector<PhysXShapePart> parts = GetQueryParts(shape, position, rotation);
	const physx::PxVec3 unitDirection = ToDirection(direction);
	const float distance = ToDistance(maxDistance, PX_MAX_SWEEP_DISTANCE);

	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eTOUCH);
	std::vector<PhysicsRaycastHit> result;

	for (const PhysXShapePart& part : parts)
	{
		HitCollector<physx::PxSweepHit> collector;

		m_scene->sweep(part.geometry.any(), part.pose, unitDirection, distance, collector, physx::PxHitFlag::eDEFAULT, GetQueryFilterData(true), &filterCallback);
		m_foundation->ThrowIfErrorsReported();

		for (const physx::PxSweepHit& hit : collector.hits)
			result.push_back(GetSweepHit(hit, position));
	}

	KeepNearestHits(result);

	return result;
}

std::vector<PhysicsBody*> PhysXWorld::OverlapShape(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const
{
	return Overlap(GetQueryParts(shape, position, rotation), filter);
}

std::vector<PhysicsPenetration> PhysXWorld::GetPenetrations(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const
{
	std::vector<PhysicsPenetration> result;

	for (const PhysXShapePart& part : GetQueryParts(shape, position, rotation))
		for (const physx::PxOverlapHit& hit : OverlapPart(part, filter))
		{
			physx::PxVec3 direction(0.0f);
			physx::PxF32 depth = 0.0f;

			const bool overlaps = physx::PxGeometryQuery::computePenetration(direction, depth, part.geometry.any(), part.pose, hit.shape->getGeometry(), physx::PxShapeExt::getGlobalPose(*hit.shape, *hit.actor));
			m_foundation->ThrowIfErrorsReported();

			if (overlaps && depth > 0.0f)
				result.push_back({ GetBody(hit.actor), hit.shape->getQueryFilterData().word2, FromPx(direction), depth });
		}

	std::stable_sort(result.begin(), result.end(), [](const PhysicsPenetration& a, const PhysicsPenetration& b) { return a.depth > b.depth; });

	// parts of the asking shape can overlap the same part of a body, the deepest one stays
	std::set<std::pair<const PhysicsBody*, unsigned int>> listed;
	std::erase_if(result, [&](const PhysicsPenetration& penetration) { return !listed.emplace(penetration.body, penetration.partIndex).second; });

	return result;
}

std::vector<PhysicsBody*> PhysXWorld::OverlapSphere(const DirectX::XMFLOAT3& center, float radius, const PhysicsQueryFilter& filter) const
{
	return Overlap({ MakeQueryPart(physx::PxSphereGeometry(CheckSize(radius)), physx::PxTransform(ToPx(center))) }, filter);
}

std::vector<PhysicsBody*> PhysXWorld::OverlapBox(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const
{
	return Overlap({ MakeQueryPart(ToBoxGeometry(halfExtents), ToPx(center, rotation)) }, filter);
}

physx::PxMaterial& PhysXWorld::GetMaterial(float friction, float restitution)
{
	THROW_INTERNAL_ERROR_IF("Friction has to be zero or positive", !(friction >= 0.0f) || !std::isfinite(friction));
	THROW_INTERNAL_ERROR_IF("Restitution has to be in range from 0 to 1", !(restitution >= 0.0f && restitution <= 1.0f));

	physx::PxMaterial*& pMaterial = m_materials[{ friction, restitution }];

	if (pMaterial == nullptr)
		pMaterial = m_foundation->GetPhysics().createMaterial(friction, friction, restitution);

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create physics material", pMaterial == nullptr);

	return *pMaterial;
}

std::vector<physx::PxActor*> PhysXWorld::GetActors() const
{
	const physx::PxActorTypeFlags types = physx::PxActorTypeFlag::eRIGID_STATIC | physx::PxActorTypeFlag::eRIGID_DYNAMIC;

	std::vector<physx::PxActor*> actors(m_scene->getNbActors(types));

	if (!actors.empty())
		m_scene->getActors(types, actors.data(), static_cast<physx::PxU32>(actors.size()));

	return actors;
}

std::vector<PhysXShapePart> PhysXWorld::GetQueryParts(const PhysicsShape& shape, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation) const
{
	const physx::PxTransform pose = ToPx(position, rotation);
	std::vector<PhysXShapePart> parts = m_geometry->GetParts(shape);

	for (PhysXShapePart& part : parts)
	{
		THROW_INTERNAL_ERROR_IF("Triangle mesh can't be the shape of a physics query, also not as a part of a compound", part.geometry.getType() == physx::PxGeometryType::eTRIANGLEMESH);
		THROW_INTERNAL_ERROR_IF("Height field can't be the shape of a physics query, also not as a part of a compound", part.geometry.getType() == physx::PxGeometryType::eHEIGHTFIELD);

		part.pose = pose * part.pose;
	}

	return parts;
}

std::optional<PhysicsRaycastHit> PhysXWorld::Cast(const std::vector<PhysXShapePart>& parts, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	const physx::PxVec3 unitDirection = ToDirection(direction);
	float distance = ToDistance(maxDistance, PX_MAX_SWEEP_DISTANCE);

	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eBLOCK);
	std::optional<PhysicsRaycastHit> result;

	for (const PhysXShapePart& part : parts)
	{
		physx::PxSweepBuffer buffer;

		const bool hasHit = m_scene->sweep(part.geometry.any(), part.pose, unitDirection, distance, buffer, physx::PxHitFlag::eDEFAULT, GetQueryFilterData(false), &filterCallback);
		m_foundation->ThrowIfErrorsReported();

		if (!hasHit || (result && buffer.block.distance >= result->distance))
			continue;

		result = GetSweepHit(buffer.block, position);

		// later parts only have to look for nearer hits
		distance = result->distance;
	}

	return result;
}

std::vector<physx::PxOverlapHit> PhysXWorld::OverlapPart(const PhysXShapePart& part, const PhysicsQueryFilter& filter) const
{
	HitCollector<physx::PxOverlapHit> collector;
	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eTOUCH);

	m_scene->overlap(part.geometry.any(), part.pose, collector, GetQueryFilterData(true), &filterCallback);
	m_foundation->ThrowIfErrorsReported();

	return std::move(collector.hits);
}

std::vector<PhysicsBody*> PhysXWorld::Overlap(const std::vector<PhysXShapePart>& parts, const PhysicsQueryFilter& filter) const
{
	std::vector<PhysicsBody*> result;
	std::unordered_set<const PhysicsBody*> listed;

	// hits are for each shape, a body is listed once
	for (const PhysXShapePart& part : parts)
		for (const physx::PxOverlapHit& hit : OverlapPart(part, filter))
			if (PhysicsBody* pBody = GetBody(hit.actor); listed.insert(pBody).second)
				result.push_back(pBody);

	return result;
}

std::function<void(const PhysicsShape&)> PhysXWorld::GetShapeCooker() const
{
	return [geometry = std::shared_ptr<const PhysXGeometry>(m_geometry)](const PhysicsShape& shape) { static_cast<void>(geometry->GetParts(shape)); };
}
