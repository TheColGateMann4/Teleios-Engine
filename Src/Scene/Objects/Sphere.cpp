#include "Sphere.h"
#include "Scene/Material.h"

Sphere::Sphere(Graphics& graphics, std::shared_ptr<Material> material, float diameter, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
	:
	Primitive(graphics, std::move(material), { .type = PrimitiveType::Sphere, .radius = diameter * 0.5f }, position, rotation, std::move(name))
{

}
