#pragma once
#include "Includes/CppIncludes.h"
#include <DirectXMath.h>

enum class PhysicsShapeType
{
	Box,
	Sphere,
	Capsule, // aligned to the Y axis
	Pyramid // rectangular base, apex at +Y, origin in the middle of the bounds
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
