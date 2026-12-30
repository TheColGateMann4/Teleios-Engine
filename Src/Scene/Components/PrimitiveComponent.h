#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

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

struct PrimitiveComponent
{
	// saved data
	PrimitiveDescription description;
};
