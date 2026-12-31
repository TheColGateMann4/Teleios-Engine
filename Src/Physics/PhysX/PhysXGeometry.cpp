#include "PhysXGeometry.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysX/PhysXConversions.h"
#include "Physics/PhysX/PhysXFoundation.h"

#include <algorithm>

using PhysXConversions::ToBoxGeometry;
using PhysXConversions::ToPx;

namespace
{
	// meshes are reference counted by PhysX, so actors which use them keep them alive by themselves
	template<class MeshType>
	class CookedMesh : public PhysicsCookedShape
	{
	public:
		CookedMesh(std::shared_ptr<PhysXFoundation> foundation, MeshType* pMesh)
			:
			m_foundation(std::move(foundation)),
			m_pMesh(pMesh)
		{

		}

		CookedMesh(const CookedMesh&) = delete;
		CookedMesh& operator=(const CookedMesh&) = delete;

		virtual ~CookedMesh() override
		{
			m_pMesh->release();
		}

	public:
		MeshType& GetMesh() const
		{
			return *m_pMesh;
		}

	private:
		std::shared_ptr<PhysXFoundation> m_foundation; // has to outlive the mesh
		MeshType* m_pMesh;
	};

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

	// PhysX turns flat clouds of points into thin boxes without an error, so they are refused here
	bool HasVolume(const std::vector<DirectX::XMFLOAT3>& points)
	{
		constexpr float tolerance = 0.0001f;

		const physx::PxVec3 origin = ToPx(points.front());

		// point furthest from the first one gives a line, the one furthest from the line a plane
		const auto GetFurthest = [&](const auto& GetDistance)
			{
				physx::PxVec3 furthest(0.0f);

				for (const DirectX::XMFLOAT3& point : points)
				{
					const physx::PxVec3 offset = ToPx(point) - origin;

					if (GetDistance(offset) > GetDistance(furthest))
						furthest = offset;
				}

				return furthest;
			};

		physx::PxVec3 line = GetFurthest([](const physx::PxVec3& offset) { return offset.magnitude(); });

		if (line.normalize() <= tolerance)
			return false;

		const physx::PxVec3 side = GetFurthest([&](const physx::PxVec3& offset) { return offset.cross(line).magnitude(); });
		physx::PxVec3 normal = line.cross(side);

		if (normal.magnitude() <= tolerance)
			return false;

		normal.normalize();

		const physx::PxVec3 top = GetFurthest([&](const physx::PxVec3& offset) { return std::fabs(offset.dot(normal)); });

		return std::fabs(top.dot(normal)) > tolerance;
	}
}

PhysXGeometry::PhysXGeometry(std::shared_ptr<PhysXFoundation> foundation)
	:
	m_foundation(std::move(foundation))
{

}

PhysXGeometry::~PhysXGeometry()
{
	for (auto& [key, pMesh] : m_pyramids)
		pMesh->release();
}

std::vector<PhysXShapePart> PhysXGeometry::GetParts(const PhysicsShape& shape) const
{
	std::vector<PhysXShapePart> result;

	if (shape.GetType() != PhysicsShapeType::Compound)
	{
		result.push_back(GetSimplePart(shape));

		return result;
	}

	const std::vector<PhysicsCompoundPart>& parts = static_cast<const PhysicsCompoundShape&>(shape).GetParts();
	result.reserve(parts.size());

	for (const PhysicsCompoundPart& part : parts)
	{
		PhysXShapePart& added = result.emplace_back(GetSimplePart(*part.shape));
		added.pose = ToPx(part.position, part.rotation) * added.pose;
		added.friction = part.friction;
		added.restitution = part.restitution;
	}

	return result;
}

void PhysXGeometry::UpdateMass(physx::PxRigidDynamic& body, float mass, const std::optional<DirectX::XMFLOAT3>& centerOfMass)
{
	std::vector<physx::PxShape*> shapes(body.getNbShapes());
	body.getShapes(shapes.data(), static_cast<physx::PxU32>(shapes.size()));

	const bool hasTriangleMesh = std::any_of(shapes.begin(), shapes.end(), [](const physx::PxShape* pShape)
		{
			return pShape->getGeometry().getType() == physx::PxGeometryType::eTRIANGLEMESH;
		});

	physx::PxVec3 center(0.0f);

	if (centerOfMass)
		center = ToPx(*centerOfMass);

	if (!hasTriangleMesh)
	{
		// trigger shapes have to be included, otherwise trigger body would have no mass
		const bool updated = physx::PxRigidBodyExt::setMassAndUpdateInertia(body, mass, centerOfMass ? &center : nullptr, true);

		THROW_INTERNAL_ERROR_IF("Failed to calculate mass of physics body", !updated);

		return;
	}

	// PhysX can't calculate inertia of triangle meshes. Only kinematic bodies have them, which the simulation
	// moves as if their mass was infinite, so inertia of the box around the shapes is enough
	physx::PxBounds3 bounds = physx::PxBounds3::empty();

	for (const physx::PxShape* pShape : shapes)
	{
		physx::PxBounds3 shapeBounds;
		physx::PxGeometryQuery::computeGeomBounds(shapeBounds, pShape->getGeometry(), pShape->getLocalPose());
		bounds.include(shapeBounds);
	}

	const physx::PxVec3 size = bounds.getDimensions().maximum(physx::PxVec3(0.01f));
	const physx::PxVec3 squared = size.multiply(size);
	const physx::PxVec3 inertia = physx::PxVec3(squared.y + squared.z, squared.x + squared.z, squared.x + squared.y) * (mass / 12.0f);

	body.setMass(mass);
	body.setMassSpaceInertiaTensor(inertia);
	body.setCMassLocalPose(physx::PxTransform(centerOfMass ? center : bounds.getCenter()));
}

PhysXShapePart PhysXGeometry::GetSimplePart(const PhysicsShape& shape) const
{
	PhysXShapePart part;

	switch (shape.GetType())
	{
		case PhysicsShapeType::Box:
			part.geometry.storeAny(ToBoxGeometry(static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents()));
			break;

		case PhysicsShapeType::Sphere:
			part.geometry.storeAny(physx::PxSphereGeometry(static_cast<const PhysicsSphereShape&>(shape).GetRadius()));
			break;

		case PhysicsShapeType::Capsule:
		{
			const PhysicsCapsuleShape& capsule = static_cast<const PhysicsCapsuleShape&>(shape);

			const float radius = capsule.GetRadius();
			const float halfHeight = capsule.GetHeight() * 0.5f - radius;

			// capsule which is not taller than its caps is a sphere
			if (halfHeight > 0.0f)
			{
				part.geometry.storeAny(physx::PxCapsuleGeometry(radius, halfHeight));

				// PhysX capsules are aligned to the X axis
				part.pose.q = physx::PxQuat(physx::PxHalfPi, physx::PxVec3(0.0f, 0.0f, 1.0f));
			}
			else
				part.geometry.storeAny(physx::PxSphereGeometry(radius));

			break;
		}

		case PhysicsShapeType::Pyramid:
			part.geometry.storeAny(physx::PxConvexMeshGeometry(&GetPyramid(static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents())));
			break;

		case PhysicsShapeType::Convex:
			part.geometry.storeAny(physx::PxConvexMeshGeometry(&GetConvexMesh(static_cast<const PhysicsConvexShape&>(shape))));
			break;

		case PhysicsShapeType::Mesh:
			part.geometry.storeAny(physx::PxTriangleMeshGeometry(&GetTriangleMesh(static_cast<const PhysicsMeshShape&>(shape))));
			break;

		case PhysicsShapeType::Compound: // handled by GetParts
		default:
			THROW_INTERNAL_ERROR("Unknown physics shape type");
	}

	return part;
}

physx::PxConvexMesh& PhysXGeometry::GetPyramid(const DirectX::XMFLOAT3& halfExtents) const
{
	std::lock_guard<std::mutex> lock(m_pyramidMutex);

	physx::PxConvexMesh*& pMesh = m_pyramids[{ { halfExtents.x, halfExtents.y, halfExtents.z } }];

	if (pMesh == nullptr)
		pMesh = CookPyramid(m_foundation->GetPhysics(), halfExtents);

	m_foundation->ThrowIfErrorsReported();
	THROW_INTERNAL_ERROR_IF("Failed to create pyramid collision mesh", pMesh == nullptr);

	return *pMesh;
}

physx::PxConvexMesh& PhysXGeometry::GetConvexMesh(const PhysicsConvexShape& shape) const
{
	const std::shared_ptr<const PhysicsCookedShape> cooked = shape.GetCookedShape([&]() -> std::shared_ptr<const PhysicsCookedShape>
		{
			const std::vector<DirectX::XMFLOAT3>& points = shape.GetPoints();

			THROW_INTERNAL_ERROR_IF("Points of convex physics shape are flat or too close together", !HasVolume(points));

			physx::PxPhysics& physics = m_foundation->GetPhysics();

			physx::PxConvexMeshDesc description;
			description.points.count = static_cast<physx::PxU32>(points.size());
			description.points.stride = sizeof(DirectX::XMFLOAT3);
			description.points.data = points.data();
			description.flags = physx::PxConvexFlag::eCOMPUTE_CONVEX | physx::PxConvexFlag::eSHIFT_VERTICES;

			// errors of earlier calls must not be taken for errors of cooking
			m_foundation->ThrowIfErrorsReported();

			physx::PxConvexMeshCookingResult::Enum result = physx::PxConvexMeshCookingResult::eSUCCESS;
			physx::PxConvexMesh* pMesh = PxCreateConvexMesh(physx::PxCookingParams(physics.getTolerancesScale()), description, physics.getPhysicsInsertionCallback(), &result);

			const std::string errors = m_foundation->TakeErrors();

			if (pMesh == nullptr)
			{
				const std::string message = "Failed to create convex collision mesh\n" + errors;
				THROW_INTERNAL_ERROR(message.c_str());
			}

			auto mesh = std::make_shared<CookedMesh<physx::PxConvexMesh>>(m_foundation, pMesh);

			// a hull which was simplified to fit the limit is accepted
			THROW_INTERNAL_ERROR_IF(errors.c_str(), !errors.empty() && result != physx::PxConvexMeshCookingResult::ePOLYGONS_LIMIT_REACHED);

			return mesh;
		});

	return static_cast<const CookedMesh<physx::PxConvexMesh>&>(*cooked).GetMesh();
}

physx::PxTriangleMesh& PhysXGeometry::GetTriangleMesh(const PhysicsMeshShape& shape) const
{
	const std::shared_ptr<const PhysicsCookedShape> cooked = shape.GetCookedShape([&]() -> std::shared_ptr<const PhysicsCookedShape>
		{
			const std::vector<DirectX::XMFLOAT3>& vertices = shape.GetVertices();
			const std::vector<std::uint32_t>& indices = shape.GetIndices();

			physx::PxPhysics& physics = m_foundation->GetPhysics();

			// the front of a triangle in PhysX is the same side as in the engine, so the winding stays
			physx::PxTriangleMeshDesc description;
			description.points.count = static_cast<physx::PxU32>(vertices.size());
			description.points.stride = sizeof(DirectX::XMFLOAT3);
			description.points.data = vertices.data();
			description.triangles.count = static_cast<physx::PxU32>(indices.size() / 3);
			description.triangles.stride = 3 * sizeof(std::uint32_t);
			description.triangles.data = indices.data();

			// models have split vertices, edges which are not welded make bodies stumble
			physx::PxCookingParams parameters(physics.getTolerancesScale());
			parameters.meshPreprocessParams |= physx::PxMeshPreprocessingFlag::eWELD_VERTICES;
			parameters.meshWeldTolerance = 0.001f;

			m_foundation->ThrowIfErrorsReported();

			physx::PxTriangleMesh* pMesh = PxCreateTriangleMesh(parameters, description, physics.getPhysicsInsertionCallback());

			const std::string errors = m_foundation->TakeErrors();

			if (pMesh == nullptr)
			{
				const std::string message = "Failed to create triangle collision mesh\n" + errors;
				THROW_INTERNAL_ERROR(message.c_str());
			}

			auto mesh = std::make_shared<CookedMesh<physx::PxTriangleMesh>>(m_foundation, pMesh);

			THROW_INTERNAL_ERROR_IF(errors.c_str(), !errors.empty());

			return mesh;
		});

	return static_cast<const CookedMesh<physx::PxTriangleMesh>&>(*cooked).GetMesh();
}
