#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Scene/SceneObject.h"

class Graphics;
class Material;

enum class PrimitiveType
{
	Box,
	Sphere,
	Capsule, // stands along Y
	Pyramid, // square or rectangular base, apex at +Y
	Plane // one sided, facing +Y
};

struct PrimitiveDescription
{
	PrimitiveType type = PrimitiveType::Box;

	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f }; // box, pyramid and plane (which ignores y)
	float radius = 0.5f; // sphere and capsule
	float height = 2.0f; // capsule, total height including both caps
};

// lit object with a generated mesh, origin is in the middle of its bounds
class Primitive : public SceneObject
{
public:
	static constexpr DirectX::XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };

	Primitive(Graphics& graphics, std::shared_ptr<Material> material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Primitive");

public:
	// collision shape matching the mesh. Plane has none, give it a thin box if it has to collide
	std::shared_ptr<const PhysicsShape> GetPhysicsShape() const;

private:
	PrimitiveDescription m_description;
};
