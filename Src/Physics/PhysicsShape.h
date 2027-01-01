#pragma once
#include "Includes/CppIncludes.h"
#include <mutex>
#include <DirectXMath.h>

enum class PhysicsShapeType
{
	Box,
	Sphere,
	Capsule, // aligned to the Y axis
	Pyramid, // rectangular base, apex at +Y, origin in the middle of the bounds
	Convex, // convex hull of points
	Mesh, // triangle mesh
	Compound // several shapes
};

// data which the backend cooks from a shape, such as a collision mesh
class PhysicsCookedShape
{
public:
	virtual ~PhysicsCookedShape() = default;
};

// immutable description of a collision shape, one object can be shared by any number of bodies
class PhysicsShape
{
public:
	PhysicsShape() = default;
	PhysicsShape(const PhysicsShape&) = delete;
	PhysicsShape& operator=(const PhysicsShape&) = delete;
	virtual ~PhysicsShape() = default;

public:
	virtual PhysicsShapeType GetType() const = 0;

public: // used by the backend
	// cooked on first use and kept as long as the shape, safe to call from several threads
	std::shared_ptr<const PhysicsCookedShape> GetCookedShape(const std::function<std::shared_ptr<const PhysicsCookedShape>()>& cook) const;

private:
	mutable std::mutex m_cookedMutex;
	mutable std::shared_ptr<const PhysicsCookedShape> m_cookedShape;
};

class PhysicsBoxShape : public PhysicsShape
{
public:
	explicit PhysicsBoxShape(DirectX::XMFLOAT3 halfExtents);

public:
	virtual PhysicsShapeType GetType() const override;

	DirectX::XMFLOAT3 GetHalfExtents() const;

private:
	DirectX::XMFLOAT3 m_halfExtents;
};

class PhysicsSphereShape : public PhysicsShape
{
public:
	explicit PhysicsSphereShape(float radius);

public:
	virtual PhysicsShapeType GetType() const override;

	float GetRadius() const;

private:
	float m_radius;
};

// aligned to the Y axis, height is the total height including both caps
class PhysicsCapsuleShape : public PhysicsShape
{
public:
	PhysicsCapsuleShape(float radius, float height);

public:
	virtual PhysicsShapeType GetType() const override;

	float GetRadius() const;
	float GetHeight() const;

private:
	float m_radius;
	float m_height;
};

class PhysicsPyramidShape : public PhysicsShape
{
public:
	explicit PhysicsPyramidShape(DirectX::XMFLOAT3 halfExtents);

public:
	virtual PhysicsShapeType GetType() const override;

	DirectX::XMFLOAT3 GetHalfExtents() const;

private:
	DirectX::XMFLOAT3 m_halfExtents;
};

// convex hull of the points, for hulls with more than 255 vertices a simpler one is used
// points which are flat or too close together throw when the first body is created
class PhysicsConvexShape : public PhysicsShape
{
public:
	explicit PhysicsConvexShape(std::span<const DirectX::XMFLOAT3> points);

public:
	virtual PhysicsShapeType GetType() const override;

	const std::vector<DirectX::XMFLOAT3>& GetPoints() const;

	// false for points which are flat or too close together for a hull
	static bool HasVolume(std::span<const DirectX::XMFLOAT3> points);

private:
	std::vector<DirectX::XMFLOAT3> m_points;
};

// triangle mesh, only for static and kinematic bodies which are not triggers
// triangles are one-sided, their front is the side from which the vertices are clockwise, as in drawn meshes
class PhysicsMeshShape : public PhysicsShape
{
public:
	PhysicsMeshShape(std::span<const DirectX::XMFLOAT3> vertices, std::span<const std::uint32_t> indices);

public:
	virtual PhysicsShapeType GetType() const override;

	const std::vector<DirectX::XMFLOAT3>& GetVertices() const;
	const std::vector<std::uint32_t>& GetIndices() const;

private:
	std::vector<DirectX::XMFLOAT3> m_vertices;
	std::vector<std::uint32_t> m_indices;
};

struct PhysicsCompoundPart
{
	std::shared_ptr<const PhysicsShape> shape; // required, can't be a compound

	// relative to the body
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // quaternion

	// taken from the body description when empty
	std::optional<float> friction;
	std::optional<float> restitution;
};

// several shapes in one body, with a mesh part it has the limits of a mesh
class PhysicsCompoundShape : public PhysicsShape
{
public:
	explicit PhysicsCompoundShape(std::vector<PhysicsCompoundPart> parts);

public:
	virtual PhysicsShapeType GetType() const override;

	const std::vector<PhysicsCompoundPart>& GetParts() const;

private:
	std::vector<PhysicsCompoundPart> m_parts;
};
