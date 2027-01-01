#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/PrimitiveComponent.h"

#include <span>

class Graphics;
class MeshGeometry;
class Scene;

// one level of detail of a basic shape
struct PrimitiveLevel
{
	PrimitiveDescription description;
	std::string material;
	float minScreenSize = 0.0f; // smallest size on the screen as a part of its height, see LodComponent
};

// one level of detail from a model file
struct ModelLevel
{
	const char* path = nullptr;
	float minScreenSize = 0.0f;
};

// creates entities with the components of common objects. Materials are names registered with Scene::AddMaterial
class EntityFactory
{
public:
	static constexpr DirectX::XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };

public: // cameras and lights
	// pitch and yaw of the free camera start from the rotation
	static Entity CreateCamera(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position = { 0.0f, 0.0f, -5.0f }, DirectX::XMFLOAT3 rotation = { 0.0f, 0.0f, 0.0f }, const CameraSettings* settings = nullptr);

	// without the mesh, for scenes without Graphics. Without settings the aspect ratio is 1
	static Entity CreateCamera(Scene& scene, DirectX::XMFLOAT3 position = { 0.0f, 0.0f, -5.0f }, DirectX::XMFLOAT3 rotation = { 0.0f, 0.0f, 0.0f }, const CameraSettings* settings = nullptr);

	static Entity CreatePointLight(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position = { -1.5f, 1.0f, -1.5f }, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

	// without the mesh of its ball, for scenes without Graphics
	static Entity CreatePointLight(Scene& scene, DirectX::XMFLOAT3 position = { -1.5f, 1.0f, -1.5f }, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

	// without a mesh. Rotation is pitch, yaw and roll, the light shines along +Z
	static Entity CreateSpotLight(Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

	static Entity CreateDirectionalLight(Scene& scene, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f });

public: // levels of detail, finest first
	// the PrimitiveComponent, which physics shapes are taken from, has the first description
	static Entity CreatePrimitiveWithLevels(Graphics& graphics, Scene& scene, std::span<const PrimitiveLevel> levels, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Primitive");

	// one file for each level, returns the root of the first. The nodes with meshes of all files have to share one transform,
	// their meshes are moved to one entity. Not for files with bones or animations
	static Entity CreateModelWithLevels(Graphics& graphics, Scene& scene, std::span<const ModelLevel> levels, float scale = 1.0f);

public: // lit objects with a generated mesh
	static Entity CreatePrimitive(Graphics& graphics, Scene& scene, const std::string& material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Primitive");

	// without the mesh, for scenes without Graphics. Its MeshSourceComponent makes it when a saved one is loaded with them
	static Entity CreatePrimitive(Scene& scene, const std::string& material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Primitive");

	static Entity CreateCube(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Cube");

	static Entity CreateSphere(Graphics& graphics, Scene& scene, const std::string& material, float diameter, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Sphere");

	static Entity CreateCapsule(Graphics& graphics, Scene& scene, const std::string& material, float diameter, float height, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Capsule");

	static Entity CreatePyramid(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Pyramid");

	static Entity CreateQuad(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT2 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Quad");

public: // lit objects with a mesh made in code. Entities with the same geometry object share its GPU buffers and are instanced
	static Entity CreateMesh(Graphics& graphics, Scene& scene, const std::string& material, std::shared_ptr<const MeshGeometry> geometry,
		DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Mesh");

	// without the mesh, for scenes without Graphics
	static Entity CreateMesh(Scene& scene, const std::string& material, std::shared_ptr<const MeshGeometry> geometry,
		DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation = noRotation, std::string name = "Mesh");

	// replaces the whole mesh of an entity of CreateMesh. The new one is drawn from the next update on, the buffers of
	// the old one are retired. Physics and audio geometry which were made from the old one stay as they are
	static void SetMesh(Graphics& graphics, Scene& scene, Entity entity, std::shared_ptr<const MeshGeometry> geometry);

	// the same for a scene without Graphics
	static void SetMesh(Scene& scene, Entity entity, std::shared_ptr<const MeshGeometry> geometry);
};
