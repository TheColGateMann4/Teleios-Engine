#pragma once
#include "Scene/Objects/Primitive.h"

class Pyramid : public Primitive
{
public:
	Pyramid(Graphics& graphics, std::shared_ptr<Material> material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Pyramid");
};
