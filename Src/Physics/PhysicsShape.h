#pragma once
#include "Includes/CppIncludes.h"
#include "System/GridChanges.h"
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
	Compound, // several shapes
	HeightField // surface of a grid of heights
};

// data which the backend cooks from a shape, such as a collision mesh
class PhysicsCookedShape
{
public:
	virtual ~PhysicsCookedShape() = default;
};

// description of a collision shape, one object can be shared by any number of bodies. Immutable, but for
// PhysicsHeightFieldShape::SetSamples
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

// surface of a square grid of heights, such as a tile of terrain. Only for static and kinematic bodies which are not triggers.
// It goes from the origin of the shape in +X and +Z. heights are samplesPerSide * samplesPerSide values, row after row
// along X, 0 is lowestHeight and 65535 is lowestHeight + heightRange. holes has one bit for each cell,
// bit (z * cells + x) % 8 of byte (z * cells + x) / 8, or is empty. Each cell is two triangles, split from its corner
// with the lowest x and z to the one with the highest. The surface has one side, from below it is not found
class PhysicsHeightFieldShape : public PhysicsShape
{
public:
	PhysicsHeightFieldShape(std::uint32_t samplesPerSide, float size, float lowestHeight, float heightRange,
		std::span<const std::uint16_t> heights, std::span<const std::uint8_t> holes = {});

public:
	virtual PhysicsShapeType GetType() const override;

	std::uint32_t GetSamplesPerSide() const;
	float GetSize() const; // along X and Z
	float GetLowestHeight() const;
	float GetHeightRange() const;
	const std::vector<std::uint16_t>& GetHeights() const;
	bool IsHole(std::uint32_t cellX, std::uint32_t cellZ) const;
	const std::vector<std::uint8_t>& GetHoles() const; // empty without holes

public: // changing, only for a shape which has one owner, such as those of TerrainEditing. Main thread only
	// copies the samples of 'changed', which includes the cells with the same x and z, from arrays like those of the
	// constructor. Bodies follow with PhysicsBody::UpdateHeightField
	void SetSamples(const GridRect& changed, std::span<const std::uint16_t> heights, std::span<const std::uint8_t> holes);

	std::uint64_t GetRevision() const;
	GridRect GetChangedSince(std::uint64_t revision) const; // in samples

private:
	std::uint32_t m_samplesPerSide;
	float m_size;
	float m_lowestHeight;
	float m_heightRange;
	std::vector<std::uint16_t> m_heights;
	std::vector<std::uint8_t> m_holes;
	GridChangeLog<1> m_changes;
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

// several shapes in one body, with a mesh or height field part it has the limits of those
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
