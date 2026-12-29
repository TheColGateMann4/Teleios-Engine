#include "Quad.h"
#include "Scene/Material.h"

Quad::Quad(Graphics& graphics, std::shared_ptr<Material> material, DirectX::XMFLOAT2 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
	:
	Primitive(graphics, std::move(material), { .type = PrimitiveType::Plane, .halfExtents = { size.x * 0.5f, 0.0f, size.y * 0.5f } }, position, rotation, std::move(name))
{

}
