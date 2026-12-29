#pragma once
#include "Scene/Objects/Primitive.h"

class Capsule : public Primitive
{
public:
	Capsule(Graphics& graphics, std::shared_ptr<Material> material, float diameter, float height, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Capsule");
};
