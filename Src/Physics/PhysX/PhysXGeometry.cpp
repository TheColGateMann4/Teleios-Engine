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

	// remembers which changes of its shape it has
	class CookedHeightField : public CookedMesh<physx::PxHeightField>
	{
	public:
		CookedHeightField(std::shared_ptr<PhysXFoundation> foundation, physx::PxHeightField* pHeightField, std::uint64_t revision_)
			:
			CookedMesh(std::move(foundation), pHeightField),
			revision(revision_)
		{

		}

		mutable std::uint64_t revision; // only of shapes which are changed, on the main thread
	};

	// rows of PhysX go along X and columns along Z, ours the other way. The result is row after row of 'rect'
	std::vector<physx::PxHeightFieldSample> MakeSamples(const PhysicsHeightFieldShape& shape, const GridRect& rect)
	{
		const std::uint32_t count = shape.GetSamplesPerSide();
		const std::vector<std::uint16_t>& heights = shape.GetHeights();

		std::vector<physx::PxHeightFieldSample> samples(size_t{ rect.width } * rect.depth);

		// in blocks, as one of the two arrays is always read or written across its rows
		constexpr std::uint32_t block = 64;

		for (std::uint32_t blockX = rect.x; blockX < rect.x + rect.width; blockX += block)
			for (std::uint32_t blockZ = rect.z; blockZ < rect.z + rect.depth; blockZ += block)
				for (std::uint32_t x = blockX; x < std::min(blockX + block, rect.x + rect.width); x++)
					for (std::uint32_t z = blockZ; z < std::min(blockZ + block, rect.z + rect.depth); z++)
					{
						// the last row and column have no cell
						const bool isHole = x + 1 < count && z + 1 < count && shape.IsHole(x, z);
						const physx::PxU8 material = isHole ? static_cast<physx::PxU8>(physx::PxHeightFieldMaterial::eHOLE) : physx::PxU8{ 0 };

						physx::PxHeightFieldSample& sample = samples[size_t{ x - rect.x } * rect.depth + (z - rect.z)];
						sample.height = static_cast<physx::PxI16>(heights[size_t{ z } * count + x] - 32768);

						// the bit of the first material splits every cell from its corner at this sample to the opposite one
						sample.materialIndex0 = physx::PxBitAndByte(material, true);
						sample.materialIndex1 = physx::PxBitAndByte(material, false);
					}

		return samples;
	}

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

bool PhysXGeometry::IsSurface(physx::PxGeometryType::Enum type)
{
	return type == physx::PxGeometryType::eTRIANGLEMESH || type == physx::PxGeometryType::eHEIGHTFIELD;
}

void PhysXGeometry::UpdateMass(physx::PxRigidDynamic& body, float mass, const std::optional<DirectX::XMFLOAT3>& centerOfMass)
{
	std::vector<physx::PxShape*> shapes(body.getNbShapes());
	body.getShapes(shapes.data(), static_cast<physx::PxU32>(shapes.size()));

	const bool hasSurface = std::any_of(shapes.begin(), shapes.end(), [](const physx::PxShape* pShape)
		{
			return IsSurface(pShape->getGeometry().getType());
		});

	physx::PxVec3 center(0.0f);

	if (centerOfMass)
		center = ToPx(*centerOfMass);

	if (!hasSurface)
	{
		// trigger shapes have to be included, otherwise trigger body would have no mass
		const bool updated = physx::PxRigidBodyExt::setMassAndUpdateInertia(body, mass, centerOfMass ? &center : nullptr, true);

		THROW_INTERNAL_ERROR_IF("Failed to calculate mass of physics body", !updated);

		return;
	}

	// PhysX can't calculate inertia of triangle meshes and height fields. Only kinematic bodies have them, which the simulation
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

		case PhysicsShapeType::HeightField:
		{
			const PhysicsHeightFieldShape& field = static_cast<const PhysicsHeightFieldShape&>(shape);

			// PhysX heights are signed, so its origin is in the middle of the range
			const float heightScale = field.GetHeightRange() / 65535.0f;
			const float cellSize = field.GetSize() / static_cast<float>(field.GetSamplesPerSide() - 1);

			part.geometry.storeAny(physx::PxHeightFieldGeometry(&GetHeightField(field), physx::PxMeshGeometryFlags(), heightScale, cellSize, cellSize));
			part.pose.p.y = field.GetLowestHeight() + 32768.0f * heightScale;

			break;
		}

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
	{
		PhysXErrorCapture capture;
		pMesh = CookPyramid(m_foundation->GetPhysics(), halfExtents);

		const std::string errors = capture.TakeErrors();

		THROW_INTERNAL_ERROR_IF(errors.c_str(), !errors.empty());
	}

	THROW_INTERNAL_ERROR_IF("Failed to create pyramid collision mesh", pMesh == nullptr);

	return *pMesh;
}

physx::PxConvexMesh& PhysXGeometry::GetConvexMesh(const PhysicsConvexShape& shape) const
{
	const std::shared_ptr<const PhysicsCookedShape> cooked = shape.GetCookedShape([&]() -> std::shared_ptr<const PhysicsCookedShape>
		{
			const std::vector<DirectX::XMFLOAT3>& points = shape.GetPoints();

			THROW_INTERNAL_ERROR_IF("Points of convex physics shape are flat or too close together", !PhysicsConvexShape::HasVolume(points));

			physx::PxPhysics& physics = m_foundation->GetPhysics();

			physx::PxConvexMeshDesc description;
			description.points.count = static_cast<physx::PxU32>(points.size());
			description.points.stride = sizeof(DirectX::XMFLOAT3);
			description.points.data = points.data();
			description.flags = physx::PxConvexFlag::eCOMPUTE_CONVEX | physx::PxConvexFlag::eSHIFT_VERTICES;

			PhysXErrorCapture capture;

			physx::PxConvexMeshCookingResult::Enum result = physx::PxConvexMeshCookingResult::eSUCCESS;
			physx::PxConvexMesh* pMesh = PxCreateConvexMesh(physx::PxCookingParams(physics.getTolerancesScale()), description, physics.getPhysicsInsertionCallback(), &result);

			const std::string errors = capture.TakeErrors();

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

			PhysXErrorCapture capture;

			physx::PxTriangleMesh* pMesh = PxCreateTriangleMesh(parameters, description, physics.getPhysicsInsertionCallback());

			const std::string errors = capture.TakeErrors();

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

physx::PxHeightField& PhysXGeometry::GetHeightField(const PhysicsHeightFieldShape& shape) const
{
	const std::shared_ptr<const PhysicsCookedShape> cooked = shape.GetCookedShape([&]() -> std::shared_ptr<const PhysicsCookedShape>
		{
			const std::uint32_t count = shape.GetSamplesPerSide();
			const std::uint64_t revision = shape.GetRevision();
			const std::vector<physx::PxHeightFieldSample> samples = MakeSamples(shape, { 0, 0, count, count });

			physx::PxHeightFieldDesc description;
			description.nbRows = count;
			description.nbColumns = count;
			description.samples.stride = sizeof(physx::PxHeightFieldSample);
			description.samples.data = samples.data();

			PhysXErrorCapture capture;

			physx::PxHeightField* pHeightField = PxCreateHeightField(description, m_foundation->GetPhysics().getPhysicsInsertionCallback());

			const std::string errors = capture.TakeErrors();

			if (pHeightField == nullptr)
			{
				const std::string message = "Failed to create height field\n" + errors;
				THROW_INTERNAL_ERROR(message.c_str());
			}

			auto field = std::make_shared<CookedHeightField>(m_foundation, pHeightField, revision);

			THROW_INTERNAL_ERROR_IF(errors.c_str(), !errors.empty());

			return field;
		});

	const CookedHeightField& field = static_cast<const CookedHeightField&>(*cooked);

	if (field.revision != shape.GetRevision())
	{
		const GridRect changed = shape.GetChangedSince(field.revision);
		const std::uint32_t count = shape.GetSamplesPerSide();

		// with a border, as PhysX keeps flags of a sample which depend on its neighbours
		GridRect rect;
		rect.x = changed.x - std::min(changed.x, 1u);
		rect.z = changed.z - std::min(changed.z, 1u);
		rect.width = std::min(changed.x + changed.width + 1, count) - rect.x;
		rect.depth = std::min(changed.z + changed.depth + 1, count) - rect.z;

		const std::vector<physx::PxHeightFieldSample> samples = MakeSamples(shape, rect);

		physx::PxHeightFieldDesc description;
		description.nbRows = rect.width;
		description.nbColumns = rect.depth;
		description.samples.stride = sizeof(physx::PxHeightFieldSample);
		description.samples.data = samples.data();

		PhysXErrorCapture capture;

		// the bounds of the field only grow with this, which is right if not as tight as it could be
		const bool isModified = field.GetMesh().modifySamples(static_cast<physx::PxI32>(rect.z), static_cast<physx::PxI32>(rect.x), description, false);

		const std::string errors = capture.TakeErrors();

		THROW_INTERNAL_ERROR_IF(("Failed to change height field\n" + errors).c_str(), !isModified || !errors.empty());

		field.revision = shape.GetRevision();
	}

	return field.GetMesh();
}
