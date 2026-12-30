#include "EntityFactory.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Scene/Scene.h"
#include "Scene/CameraFrustumMesh.h"
#include "Scene/LightSphereMesh.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

Entity EntityFactory::CreateCamera(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, const CameraSettings* settings)
{
	CameraSettings cameraSettings = {};

	if (settings != nullptr)
	{
		cameraSettings = *settings;

		THROW_OBJECT_STATE_ERROR_IF("Member of camera settings was not initialized", cameraSettings.fovAngleY == 0.0f || cameraSettings.aspectRatio == 0.0f || cameraSettings.nearZ == 0.0f || cameraSettings.farZ == 0.0f);
		THROW_OBJECT_STATE_ERROR_IF("NearZ can't be the same value as FarZ", cameraSettings.nearZ == cameraSettings.farZ);
	}
	else
		cameraSettings.aspectRatio = float(graphics.GetWidth()) / float(graphics.GetHeight());

	const Entity entity = scene.CreateEntity("Camera");
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetEulerRotation(rotation);
	transform.SetPosition(position);

	registry.Add<CameraComponent>(entity).settings = cameraSettings;

	FreeCameraComponent& freeCamera = registry.Add<FreeCameraComponent>(entity);
	freeCamera.pitch = rotation.x;
	freeCamera.yaw = rotation.y;

	MeshComponent mesh;
	mesh.meshes.push_back(CameraFrustumMesh::Build(graphics, entity, cameraSettings));
	registry.Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreatePointLight(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 color)
{
	const Entity entity = scene.CreateEntity("PointLight");
	Registry& registry = scene.GetRegistry();

	registry.Get<TransformComponent>(entity).SetPosition(position);
	registry.Add<PointLightComponent>(entity).color = color;

	LightSphereComponent& lightSphere = registry.Add<LightSphereComponent>(entity);
	lightSphere.lightIndexConstant = LightSphereMesh::CreateLightIndexConstant();

	MeshComponent mesh;
	mesh.meshes.push_back(LightSphereMesh::Build(graphics, entity, lightSphere));
	registry.Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreateSpotLight(Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color)
{
	const Entity entity = scene.CreateEntity("SpotLight");
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetEulerRotation(rotation);

	registry.Add<SpotLightComponent>(entity).color = color;

	return entity;
}

Entity EntityFactory::CreateDirectionalLight(Scene& scene, DirectX::XMFLOAT3 rotation, DirectX::XMFLOAT3 color)
{
	const Entity entity = scene.CreateEntity("DirectionalLight");
	Registry& registry = scene.GetRegistry();

	registry.Get<TransformComponent>(entity).SetEulerRotation(rotation);
	registry.Add<DirectionalLightComponent>(entity).color = color;

	return entity;
}

Entity EntityFactory::CreatePrimitive(Graphics& graphics, Scene& scene, const std::string& material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	const Entity entity = scene.CreateEntity(std::move(name));
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	registry.Add<PrimitiveComponent>(entity).description = description;
	registry.Add<MaterialComponent>(entity).materials = { material };

	MeshComponent mesh;
	mesh.meshes.push_back(PrimitiveMesh::Build(graphics, entity, description));
	registry.Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreateCube(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	return CreatePrimitive(graphics, scene, material, { .type = PrimitiveType::Box, .halfExtents = { size.x * 0.5f, size.y * 0.5f, size.z * 0.5f } }, position, rotation, std::move(name));
}

Entity EntityFactory::CreateSphere(Graphics& graphics, Scene& scene, const std::string& material, float diameter, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	return CreatePrimitive(graphics, scene, material, { .type = PrimitiveType::Sphere, .radius = diameter * 0.5f }, position, rotation, std::move(name));
}

Entity EntityFactory::CreateCapsule(Graphics& graphics, Scene& scene, const std::string& material, float diameter, float height, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	return CreatePrimitive(graphics, scene, material, { .type = PrimitiveType::Capsule, .radius = diameter * 0.5f, .height = height }, position, rotation, std::move(name));
}

Entity EntityFactory::CreatePyramid(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	return CreatePrimitive(graphics, scene, material, { .type = PrimitiveType::Pyramid, .halfExtents = { size.x * 0.5f, size.y * 0.5f, size.z * 0.5f } }, position, rotation, std::move(name));
}

Entity EntityFactory::CreateQuad(Graphics& graphics, Scene& scene, const std::string& material, DirectX::XMFLOAT2 size, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	return CreatePrimitive(graphics, scene, material, { .type = PrimitiveType::Plane, .halfExtents = { size.x * 0.5f, 0.0f, size.y * 0.5f } }, position, rotation, std::move(name));
}
