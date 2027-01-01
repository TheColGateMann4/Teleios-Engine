#include "PhysicsShape.h"
#include "Macros/ErrorMacros.h"

namespace
{
	void CheckSize(float size)
	{
		THROW_INTERNAL_ERROR_IF("Size of physics shape has to be positive", !(size > 0.0f) || !std::isfinite(size));
	}

	void CheckSize(const DirectX::XMFLOAT3& size)
	{
		CheckSize(size.x);
		CheckSize(size.y);
		CheckSize(size.z);
	}

	void CheckPoints(const std::vector<DirectX::XMFLOAT3>& points)
	{
		for (const DirectX::XMFLOAT3& point : points)
		{
			THROW_INTERNAL_ERROR_IF("Points of physics shape have to be finite", !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z));
		}
	}
}

std::shared_ptr<const PhysicsCookedShape> PhysicsShape::GetCookedShape(const std::function<std::shared_ptr<const PhysicsCookedShape>()>& cook) const
{
	std::lock_guard<std::mutex> lock(m_cookedMutex);

	if (m_cookedShape == nullptr)
		m_cookedShape = cook();

	return m_cookedShape;
}

PhysicsBoxShape::PhysicsBoxShape(DirectX::XMFLOAT3 halfExtents)
	:
	m_halfExtents(halfExtents)
{
	CheckSize(m_halfExtents);
}

PhysicsShapeType PhysicsBoxShape::GetType() const
{
	return PhysicsShapeType::Box;
}

DirectX::XMFLOAT3 PhysicsBoxShape::GetHalfExtents() const
{
	return m_halfExtents;
}

PhysicsSphereShape::PhysicsSphereShape(float radius)
	:
	m_radius(radius)
{
	CheckSize(m_radius);
}

PhysicsShapeType PhysicsSphereShape::GetType() const
{
	return PhysicsShapeType::Sphere;
}

float PhysicsSphereShape::GetRadius() const
{
	return m_radius;
}

PhysicsCapsuleShape::PhysicsCapsuleShape(float radius, float height)
	:
	m_radius(radius),
	m_height(height)
{
	CheckSize(m_radius);
	CheckSize(m_height);
}

PhysicsShapeType PhysicsCapsuleShape::GetType() const
{
	return PhysicsShapeType::Capsule;
}

float PhysicsCapsuleShape::GetRadius() const
{
	return m_radius;
}

float PhysicsCapsuleShape::GetHeight() const
{
	return m_height;
}

PhysicsPyramidShape::PhysicsPyramidShape(DirectX::XMFLOAT3 halfExtents)
	:
	m_halfExtents(halfExtents)
{
	CheckSize(m_halfExtents);
}

PhysicsShapeType PhysicsPyramidShape::GetType() const
{
	return PhysicsShapeType::Pyramid;
}

DirectX::XMFLOAT3 PhysicsPyramidShape::GetHalfExtents() const
{
	return m_halfExtents;
}

PhysicsConvexShape::PhysicsConvexShape(std::span<const DirectX::XMFLOAT3> points)
	:
	m_points(points.begin(), points.end())
{
	THROW_INTERNAL_ERROR_IF("Convex physics shape needs at least 4 points", m_points.size() < 4);
	CheckPoints(m_points);
}

PhysicsShapeType PhysicsConvexShape::GetType() const
{
	return PhysicsShapeType::Convex;
}

const std::vector<DirectX::XMFLOAT3>& PhysicsConvexShape::GetPoints() const
{
	return m_points;
}

bool PhysicsConvexShape::HasVolume(std::span<const DirectX::XMFLOAT3> points)
{
	using namespace DirectX;

	// PhysX turns flat clouds of points into thin boxes without an error, so they have to be refused
	constexpr float tolerance = 0.0001f;

	if (points.empty())
		return false;

	const XMVECTOR origin = XMLoadFloat3(&points.front());

	const auto GetLength = [](FXMVECTOR vector) { return XMVectorGetX(XMVector3Length(vector)); };

	// point furthest from the first one gives a line, the one furthest from the line a plane
	const auto GetFurthest = [&](const auto& GetDistance)
		{
			XMVECTOR furthest = XMVectorZero();

			for (const XMFLOAT3& point : points)
			{
				const XMVECTOR offset = XMLoadFloat3(&point) - origin;

				if (GetDistance(offset) > GetDistance(furthest))
					furthest = offset;
			}

			return furthest;
		};

	XMVECTOR line = GetFurthest(GetLength);

	if (GetLength(line) <= tolerance)
		return false;

	line = XMVector3Normalize(line);

	const XMVECTOR side = GetFurthest([&](FXMVECTOR offset) { return GetLength(XMVector3Cross(offset, line)); });
	XMVECTOR normal = XMVector3Cross(line, side);

	if (GetLength(normal) <= tolerance)
		return false;

	normal = XMVector3Normalize(normal);

	const auto GetHeight = [&](FXMVECTOR offset) { return std::fabs(XMVectorGetX(XMVector3Dot(offset, normal))); };

	return GetHeight(GetFurthest(GetHeight)) > tolerance;
}

PhysicsMeshShape::PhysicsMeshShape(std::span<const DirectX::XMFLOAT3> vertices, std::span<const std::uint32_t> indices)
	:
	m_vertices(vertices.begin(), vertices.end()),
	m_indices(indices.begin(), indices.end())
{
	THROW_INTERNAL_ERROR_IF("Mesh physics shape needs at least one triangle", m_indices.empty());
	THROW_INTERNAL_ERROR_IF("Index count of mesh physics shape has to be a multiple of 3", m_indices.size() % 3 != 0);

	for (const std::uint32_t index : m_indices)
	{
		THROW_INTERNAL_ERROR_IF("Index of mesh physics shape is out of range", index >= m_vertices.size());
	}

	CheckPoints(m_vertices);
}

PhysicsShapeType PhysicsMeshShape::GetType() const
{
	return PhysicsShapeType::Mesh;
}

const std::vector<DirectX::XMFLOAT3>& PhysicsMeshShape::GetVertices() const
{
	return m_vertices;
}

const std::vector<std::uint32_t>& PhysicsMeshShape::GetIndices() const
{
	return m_indices;
}

PhysicsCompoundShape::PhysicsCompoundShape(std::vector<PhysicsCompoundPart> parts)
	:
	m_parts(std::move(parts))
{
	THROW_INTERNAL_ERROR_IF("Compound physics shape needs at least one part", m_parts.empty());

	for (const PhysicsCompoundPart& part : m_parts)
	{
		THROW_INTERNAL_ERROR_IF("Part of compound physics shape has no shape", part.shape == nullptr);
		THROW_INTERNAL_ERROR_IF("Compound physics shape can't contain another compound", part.shape->GetType() == PhysicsShapeType::Compound);
	}
}

PhysicsShapeType PhysicsCompoundShape::GetType() const
{
	return PhysicsShapeType::Compound;
}

const std::vector<PhysicsCompoundPart>& PhysicsCompoundShape::GetParts() const
{
	return m_parts;
}

PhysicsHeightFieldShape::PhysicsHeightFieldShape(std::uint32_t samplesPerSide, float size, float lowestHeight, float heightRange,
	std::span<const std::uint16_t> heights, std::span<const std::uint8_t> holes)
	:
	m_samplesPerSide(samplesPerSide),
	m_size(size),
	m_lowestHeight(lowestHeight),
	m_heightRange(heightRange),
	m_heights(heights.begin(), heights.end()),
	m_holes(holes.begin(), holes.end())
{
	CheckSize(m_size);
	CheckSize(m_heightRange);
	THROW_INTERNAL_ERROR_IF("Lowest height of height field physics shape has to be finite", !std::isfinite(m_lowestHeight));
	THROW_INTERNAL_ERROR_IF("Height field physics shape needs from 2 to 32769 samples per side", m_samplesPerSide < 2 || m_samplesPerSide > 32769);
	THROW_INTERNAL_ERROR_IF("Number of heights of height field physics shape doesn't fit its samples", m_heights.size() != size_t{ m_samplesPerSide } * m_samplesPerSide);

	const size_t cells = m_samplesPerSide - 1;
	THROW_INTERNAL_ERROR_IF("Number of holes of height field physics shape doesn't fit its samples", !m_holes.empty() && m_holes.size() != (cells * cells + 7) / 8);
}

PhysicsShapeType PhysicsHeightFieldShape::GetType() const
{
	return PhysicsShapeType::HeightField;
}

std::uint32_t PhysicsHeightFieldShape::GetSamplesPerSide() const
{
	return m_samplesPerSide;
}

float PhysicsHeightFieldShape::GetSize() const
{
	return m_size;
}

float PhysicsHeightFieldShape::GetLowestHeight() const
{
	return m_lowestHeight;
}

float PhysicsHeightFieldShape::GetHeightRange() const
{
	return m_heightRange;
}

const std::vector<std::uint16_t>& PhysicsHeightFieldShape::GetHeights() const
{
	return m_heights;
}

bool PhysicsHeightFieldShape::IsHole(std::uint32_t cellX, std::uint32_t cellZ) const
{
	if (m_holes.empty())
		return false;

	const size_t bit = size_t{ cellZ } * (m_samplesPerSide - 1) + cellX;

	return (m_holes[bit / 8] >> (bit % 8) & 1) != 0;
}

const std::vector<std::uint8_t>& PhysicsHeightFieldShape::GetHoles() const
{
	return m_holes;
}

void PhysicsHeightFieldShape::SetSamples(const GridRect& changed, std::span<const std::uint16_t> heights, std::span<const std::uint8_t> holes)
{
	const size_t cells = m_samplesPerSide - 1;

	THROW_INTERNAL_ERROR_IF("Number of heights of height field physics shape doesn't fit its samples", heights.size() != m_heights.size());
	THROW_INTERNAL_ERROR_IF("Number of holes of height field physics shape doesn't fit its samples", !holes.empty() && holes.size() != (cells * cells + 7) / 8);
	THROW_INTERNAL_ERROR_IF("Changed part of height field physics shape is outside of it",
		changed.IsEmpty() || changed.x + changed.width > m_samplesPerSide || changed.z + changed.depth > m_samplesPerSide);

	for (std::uint32_t z = changed.z; z < changed.z + changed.depth; z++)
	{
		const size_t first = size_t{ z } * m_samplesPerSide + changed.x;

		std::copy_n(heights.begin() + first, changed.width, m_heights.begin() + first);
	}

	m_holes.assign(holes.begin(), holes.end());

	m_changes.Add({ changed });
}

std::uint64_t PhysicsHeightFieldShape::GetRevision() const
{
	return m_changes.GetRevision();
}

GridRect PhysicsHeightFieldShape::GetChangedSince(std::uint64_t revision) const
{
	return m_changes.GetSince(revision)[0];
}
