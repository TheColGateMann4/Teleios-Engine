#pragma once
#include "Scene/Objects/Primitive.h"

class Quad : public Primitive
{
public:
	Quad(Graphics& graphics, std::shared_ptr<Material> material, DirectX::XMFLOAT2 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Quad");
};
