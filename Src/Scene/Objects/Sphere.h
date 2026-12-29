#pragma once
#include "Scene/Objects/Primitive.h"

class Sphere : public Primitive
{
public:
	Sphere(Graphics& graphics, std::shared_ptr<Material> material, float diameter, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Sphere");
};
