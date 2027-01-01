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
