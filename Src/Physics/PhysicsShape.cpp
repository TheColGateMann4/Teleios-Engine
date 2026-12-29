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
