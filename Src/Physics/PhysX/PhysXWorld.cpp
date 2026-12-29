#include "PhysXWorld.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXBody.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXFoundation.h"

#include <algorithm>

using PhysXConversions::CheckSize;
using PhysXConversions::FromPx;
using PhysXConversions::ToBoxGeometry;
using PhysXConversions::ToDirection;
using PhysXConversions::ToDistance;
using PhysXConversions::ToPx;

namespace
{
	// same corners as the drawn pyramid
	physx::PxConvexMesh* CookPyramid(physx::PxPhysics& physics, const DirectX::XMFLOAT3& halfExtents)
	{
		const float x = halfExtents.x;
		const float y = halfExtents.y;
		const float z = halfExtents.z;

		const physx::PxVec3 vertices[] = { { 0.0f, y, 0.0f }, { -x, -y, -z }, { x, -y, -z }, { x, -y, z }, { -x, -y, z } };

		physx::PxConvexMeshDesc description;
		description.points.count = static_cast<physx::PxU32>(std::size(vertices));
		description.points.stride = sizeof(physx::PxVec3);
		description.points.data = vertices;
		description.flags = physx::PxConvexFlag::eCOMPUTE_CONVEX;

		return PxCreateConvexMesh(physx::PxCookingParams(physics.getTolerancesScale()), description, physics.getPhysicsInsertionCallback());
	}

	// constantBlock holds one mask of colliding layers for every layer, layer index of shape is in word0
	physx::PxFilterFlags FilterShader(
		physx::PxFilterObjectAttributes attributes0, physx::PxFilterData filterData0,
		physx::PxFilterObjectAttributes attributes1, physx::PxFilterData filterData1,
		physx::PxPairFlags& pairFlags, const void* constantBlock, physx::PxU32 constantBlockSize)
	{
		const physx::PxU32* layerMasks = static_cast<const physx::PxU32*>(constantBlock);

		if ((layerMasks[filterData0.word0] & (1u << filterData1.word0)) == 0)
			return physx::PxFilterFlag::eSUPPRESS;

		// there are no trigger callbacks yet, so trigger pairs have nothing to do
		if (physx::PxFilterObjectIsTrigger(attributes0) || physx::PxFilterObjectIsTrigger(attributes1))
			return physx::PxFilterFlag::eSUPPRESS;

		pairFlags = physx::PxPairFlag::eCONTACT_DEFAULT;

		return physx::PxFilterFlag::eDEFAULT;
	}

	// shapes keep layer in word0 and trigger flag in word1 of their query filter data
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
		virtual physx::PxQueryHitType::Enum preFilter(const physx::PxFilterData&, const physx::PxShape* shape, const physx::PxRigidActor*, physx::PxHitFlags&) override
		{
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

	// userData of every actor points at its body
	PhysXBody* GetBody(const physx::PxActor* actor)
	{
		return static_cast<PhysXBody*>(actor->userData);
	}

	template<class HitType>
	PhysicsRaycastHit GetHit(const HitType& hit)
	{
		return { GetBody(hit.actor), FromPx(hit.position), FromPx(hit.normal), hit.distance };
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

	m_dispatcher.reset(physx::PxDefaultCpuDispatcherCreate(options.GetWorkerThreadCount()));

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create physics dispatcher", m_dispatcher == nullptr);

	physx::PxSceneDesc sceneDescription(m_foundation->GetPhysics().getTolerancesScale());
	sceneDescription.gravity = ToPx(options.GetGravity());
	sceneDescription.cpuDispatcher = m_dispatcher.get();
	sceneDescription.filterShader = FilterShader;
	sceneDescription.filterShaderData = m_layerMasks;
	sceneDescription.filterShaderDataSize = sizeof(m_layerMasks);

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

	for (auto& [key, pMesh] : m_pyramids)
		pMesh->release();
}

void PhysXWorld::Update(float deltaTime, const std::function<void(float)>& onFixedStep)
{
	THROW_INTERNAL_ERROR_IF("Delta time has to be zero or positive", !(deltaTime >= 0.0f) || !std::isfinite(deltaTime));

	m_accumulator += deltaTime;

	for (unsigned int step = 0; step < m_maxStepsPerUpdate && m_accumulator >= m_fixedTimestep; step++)
	{
		if (onFixedStep)
			onFixedStep(m_fixedTimestep);

		m_scene->simulate(m_fixedTimestep);
		m_scene->fetchResults(true);
		m_foundation->ThrowIfErrorsReported();

		m_accumulator -= m_fixedTimestep;
	}

	if (m_accumulator >= m_fixedTimestep)
		m_accumulator = std::fmod(m_accumulator, m_fixedTimestep);
}

float PhysXWorld::GetInterpolationAlpha() const
{
	return m_accumulator / m_fixedTimestep;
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

std::unique_ptr<PhysicsBody> PhysXWorld::CreateBody(const PhysicsBodyDescription& description)
{
	physx::PxPhysics& physics = m_foundation->GetPhysics();

	THROW_INTERNAL_ERROR_IF("Physics body description has no shape", description.shape == nullptr);

	const PhysicsShape& shape = *description.shape;
	const bool isStatic = description.motionType == PhysicsMotionType::Static;

	THROW_INTERNAL_ERROR_IF("Physics layer has to be in range from 0 to 31", description.layer >= layerCount);
	THROW_INTERNAL_ERROR_IF("Mass of physics body has to be positive", !isStatic && (!(description.mass > 0.0f) || !std::isfinite(description.mass)));

	// geometry
	physx::PxGeometryHolder geometry;
	physx::PxTransform shapePose(physx::PxIdentity);
	{
		switch (shape.GetType())
		{
			case PhysicsShapeType::Box:
				geometry.storeAny(ToBoxGeometry(static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents()));
				break;

			case PhysicsShapeType::Sphere:
				geometry.storeAny(physx::PxSphereGeometry(static_cast<const PhysicsSphereShape&>(shape).GetRadius()));
				break;

			case PhysicsShapeType::Capsule:
			{
				const PhysicsCapsuleShape& capsule = static_cast<const PhysicsCapsuleShape&>(shape);

				const float radius = capsule.GetRadius();
				const float halfHeight = capsule.GetHeight() * 0.5f - radius;

				// capsule which is not taller than its caps is a sphere
				if (halfHeight > 0.0f)
				{
					geometry.storeAny(physx::PxCapsuleGeometry(radius, halfHeight));

					// PhysX capsules are aligned to the X axis
					shapePose.q = physx::PxQuat(physx::PxHalfPi, physx::PxVec3(0.0f, 0.0f, 1.0f));
				}
				else
					geometry.storeAny(physx::PxSphereGeometry(radius));

				break;
			}

			case PhysicsShapeType::Pyramid:
				geometry.storeAny(physx::PxConvexMeshGeometry(&GetPyramid(static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents())));
				break;

			default:
				THROW_INTERNAL_ERROR("Unknown physics shape type");
		}
	}

	physx::PxMaterial& material = GetMaterial(description.friction, description.restitution);
	const physx::PxTransform pose = ToPx(description.position, description.rotation);

	// released automatically until a body takes it over
	std::unique_ptr<physx::PxRigidActor, Releaser> pActor;

	if (isStatic)
		pActor.reset(physics.createRigidStatic(pose));
	else
		pActor.reset(physics.createRigidDynamic(pose));

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create physics body", pActor == nullptr);

	// shape
	{
		physx::PxShapeFlags shapeFlags = physx::PxShapeFlag::eSCENE_QUERY_SHAPE | physx::PxShapeFlag::eVISUALIZATION;
		shapeFlags |= description.isTrigger ? physx::PxShapeFlag::eTRIGGER_SHAPE : physx::PxShapeFlag::eSIMULATION_SHAPE;

		physx::PxShape* pShape = physx::PxRigidActorExt::createExclusiveShape(*pActor, geometry.any(), material, shapeFlags);

		if (pShape == nullptr)
		{
			m_foundation->ThrowIfErrorsReported();
			THROW_INTERNAL_ERROR("Failed to create physics shape");
		}

		pShape->setLocalPose(shapePose);
		pShape->setSimulationFilterData(physx::PxFilterData(description.layer, 0, 0, 0));
		pShape->setQueryFilterData(physx::PxFilterData(description.layer, description.isTrigger ? 1u : 0u, 0, 0));
	}

	if (physx::PxRigidDynamic* pRigidDynamic = pActor->is<physx::PxRigidDynamic>())
	{
		// trigger shapes have to be included, otherwise trigger body would have no mass
		physx::PxRigidBodyExt::setMassAndUpdateInertia(*pRigidDynamic, description.mass, nullptr, true);

		if (description.motionType == PhysicsMotionType::Kinematic)
			pRigidDynamic->setRigidBodyFlag(physx::PxRigidBodyFlag::eKINEMATIC, true);
	}

	std::unique_ptr<PhysXBody> body = std::make_unique<PhysXBody>(m_foundation, pActor.get(), description);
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

	std::sort(result.begin(), result.end(), [](const PhysicsRaycastHit& a, const PhysicsRaycastHit& b) { return a.distance < b.distance; });

	return result;
}

std::optional<PhysicsRaycastHit> PhysXWorld::SphereCast(const DirectX::XMFLOAT3& origin, float radius, const DirectX::XMFLOAT3& direction, float maxDistance, const PhysicsQueryFilter& filter) const
{
	physx::PxSweepBuffer buffer;
	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eBLOCK);

	const bool hasHit = m_scene->sweep(physx::PxSphereGeometry(CheckSize(radius)), physx::PxTransform(ToPx(origin)), ToDirection(direction), ToDistance(maxDistance, PX_MAX_SWEEP_DISTANCE), buffer, physx::PxHitFlag::eDEFAULT, GetQueryFilterData(false), &filterCallback);
	m_foundation->ThrowIfErrorsReported();

	if (!hasHit)
		return std::nullopt;

	PhysicsRaycastHit hit = GetHit(buffer.block);

	// PhysX does not provide a position for initial overlaps
	if (buffer.block.hadInitialOverlap())
		hit.point = origin;

	return hit;
}

std::vector<PhysicsBody*> PhysXWorld::OverlapSphere(const DirectX::XMFLOAT3& center, float radius, const PhysicsQueryFilter& filter) const
{
	return Overlap(physx::PxSphereGeometry(CheckSize(radius)), physx::PxTransform(ToPx(center)), filter);
}

std::vector<PhysicsBody*> PhysXWorld::OverlapBox(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT4& rotation, const PhysicsQueryFilter& filter) const
{
	return Overlap(ToBoxGeometry(halfExtents), ToPx(center, rotation), filter);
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

physx::PxConvexMesh& PhysXWorld::GetPyramid(const DirectX::XMFLOAT3& halfExtents)
{
	physx::PxConvexMesh*& pMesh = m_pyramids[{ { halfExtents.x, halfExtents.y, halfExtents.z } }];

	if (pMesh == nullptr)
		pMesh = CookPyramid(m_foundation->GetPhysics(), halfExtents);

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create pyramid collision mesh", pMesh == nullptr);

	return *pMesh;
}

std::vector<physx::PxActor*> PhysXWorld::GetActors() const
{
	const physx::PxActorTypeFlags types = physx::PxActorTypeFlag::eRIGID_STATIC | physx::PxActorTypeFlag::eRIGID_DYNAMIC;

	std::vector<physx::PxActor*> actors(m_scene->getNbActors(types));

	if (!actors.empty())
		m_scene->getActors(types, actors.data(), static_cast<physx::PxU32>(actors.size()));

	return actors;
}

std::vector<PhysicsBody*> PhysXWorld::Overlap(const physx::PxGeometry& geometry, const physx::PxTransform& pose, const PhysicsQueryFilter& filter) const
{
	HitCollector<physx::PxOverlapHit> collector;
	QueryFilterCallback filterCallback(filter, physx::PxQueryHitType::eTOUCH);

	m_scene->overlap(geometry, pose, collector, GetQueryFilterData(true), &filterCallback);
	m_foundation->ThrowIfErrorsReported();

	std::vector<PhysicsBody*> result;
	result.reserve(collector.hits.size());

	for (const physx::PxOverlapHit& hit : collector.hits)
		result.push_back(GetBody(hit.actor));

	return result;
}
