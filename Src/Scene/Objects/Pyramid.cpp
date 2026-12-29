#include "Pyramid.h"
#include "Scene/Material.h"

Pyramid::Pyramid(Graphics& graphics, std::shared_ptr<Material> material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
	:
	Primitive(graphics, std::move(material), { .type = PrimitiveType::Pyramid, .halfExtents = { size.x * 0.5f, size.y * 0.5f, size.z * 0.5f } }, position, rotation, std::move(name))
{

}
