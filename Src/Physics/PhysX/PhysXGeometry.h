#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsShape.h"
#include <mutex>
#include <DirectXMath.h>

#include <physx/PxPhysicsAPI.h>

class PhysXFoundation;

// internal to the PhysX backend
// one PxShape to be, a simple engine shape gives one, a compound one for each of its parts
struct PhysXShapePart
{
	physx::PxGeometryHolder geometry;
	physx::PxTransform pose = physx::PxTransform(physx::PxIdentity); // relative to the body or query

	// set by parts of a compound which have their own
	std::optional<float> friction;
	std::optional<float> restitution;
};

// turns engine shapes into PhysX geometry
class PhysXGeometry
{
public:
	explicit PhysXGeometry(std::shared_ptr<PhysXFoundation> foundation);
	PhysXGeometry(const PhysXGeometry&) = delete;
	PhysXGeometry& operator=(const PhysXGeometry&) = delete;
	~PhysXGeometry();

public:
	// index in the result is the part index of the shape
	// geometry refers to meshes which live as long as the shape or this object
	std::vector<PhysXShapePart> GetParts(const PhysicsShape& shape) const;

	// triangle meshes and height fields, which have no volume: only for static and kinematic bodies, no triggers or queries
	static bool IsSurface(physx::PxGeometryType::Enum type);

	// mass, inertia and center of mass from the shapes of the actor, the center of mass can be given
	static void UpdateMass(physx::PxRigidDynamic& body, float mass, const std::optional<DirectX::XMFLOAT3>& centerOfMass);

private:
	PhysXShapePart GetSimplePart(const PhysicsShape& shape) const;

	physx::PxConvexMesh& GetPyramid(const DirectX::XMFLOAT3& halfExtents) const;
	physx::PxConvexMesh& GetConvexMesh(const PhysicsConvexShape& shape) const;
	physx::PxTriangleMesh& GetTriangleMesh(const PhysicsMeshShape& shape) const;
	physx::PxHeightField& GetHeightField(const PhysicsHeightFieldShape& shape) const;

private:
	std::shared_ptr<PhysXFoundation> m_foundation;

	mutable std::mutex m_pyramidMutex;
	mutable std::map<std::array<float, 3>, physx::PxConvexMesh*> m_pyramids; // key: half extents
};
