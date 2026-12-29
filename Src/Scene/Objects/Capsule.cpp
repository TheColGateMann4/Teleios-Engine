#include "Capsule.h"
#include "Scene/Material.h"

Capsule::Capsule(Graphics& graphics, std::shared_ptr<Material> material, float diameter, float height, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
	:
	Primitive(graphics, std::move(material), { .type = PrimitiveType::Capsule, .radius = diameter * 0.5f, .height = height }, position, rotation, std::move(name))
{

}
