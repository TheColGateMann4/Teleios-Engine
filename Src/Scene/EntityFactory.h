#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/PrimitiveComponent.h"

class Graphics;
class Scene;

// creates entities with the components of common objects. Materials are names registered with Scene::AddMaterial
class EntityFactory
{
public:
	static constexpr DirectX::XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };

public: // cameras and lights
	// pitch and yaw of the free camera start from the rotation
	static Entity CreateCamera(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position = { 0.0f, 0.0f, -5.0f }, DirectX::XMFLOAT3 rotation = { 0.0f, 0.0f, 0.0f }, const CameraSettings* settings = nullptr);

	static Entity CreatePointLight(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position = { -1.5f, 1.0f, -1.5f }, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

	// without a mesh. Rotation is pitch, yaw and roll, the light shines along +Z
	static Entity CreateSpotLight(Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

	static Entity CreateDirectionalLight(Scene& scene, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

public: // lit objects with a generated mesh
	static Entity CreatePrimitive(Graphics& graphics, Scene& scene, const std::string& material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Primitive");

	static Entity CreateCube(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Cube");

	static Entity CreateSphere(Graphics& graphics, Scene& scene, const std::string& material, float diameter, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Sphere");

	static Entity CreateCapsule(Graphics& graphics, Scene& scene, const std::string& material, float diameter, float height, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Capsule");

	static Entity CreatePyramid(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Pyramid");

	static Entity CreateQuad(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT2 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Quad");
};
