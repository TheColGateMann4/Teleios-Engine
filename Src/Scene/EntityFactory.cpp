#include "EntityFactory.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Scene/Scene.h"
#include "Scene/CameraFrustumMesh.h"
#include "Scene/LightSphereMesh.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/GeneratedMesh.h"
#include "Scene/Components/MeshReplacementComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Systems/TransformSystem.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

namespace
{
	void AddSource(Registry& registry, Entity entity, MeshSourceType type, const PrimitiveDescription& primitive = {})
	{
		MeshSource source;
		source.type = type;
		source.primitive = primitive;

		registry.Add<MeshSourceComponent>(entity).meshes.push_back(std::move(source));
	}

	// the entity and everything below it
	void CollectTree(const Registry& registry, Entity entity, std::vector<Entity>& entities)
	{
		entities.push_back(entity);

		for (const Entity child : registry.Get<HierarchyComponent>(entity).children)
			CollectTree(registry, child, entities);
	}
}

Entity EntityFactory::CreatePrimitiveWithLevels(Graphics& graphics, Scene& scene, std::span<const PrimitiveLevel> levels, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	THROW_INTERNAL_ERROR_IF("Levels of detail need at least one level", levels.empty());

	const Entity entity = CreatePrimitive(graphics, scene, levels.front().material, levels.front().description, position, rotation, std::move(name));
	Registry& registry = scene.GetRegistry();

	LodComponent lod;
	lod.levels.push_back({ levels.front().minScreenSize, { 0 } });

	for (unsigned int i = 1; i < levels.size(); i++)
	{
		registry.Get<MeshComponent>(entity).meshes.push_back(PrimitiveMesh::Build(graphics, entity, levels[i].description));
		registry.Get<MaterialComponent>(entity).materials.push_back(levels[i].material);
		registry.Get<MeshSourceComponent>(entity).meshes.push_back({ .type = MeshSourceType::Primitive, .primitive = levels[i].description });
		lod.levels.push_back({ levels[i].minScreenSize, { i } });
	}

	registry.Add<LodComponent>(entity, std::move(lod));

	return entity;
}

Entity EntityFactory::CreateModelWithLevels(Graphics& graphics, Scene& scene, std::span<const ModelLevel> levels, float scale)
{
	THROW_INTERNAL_ERROR_IF("Levels of detail need at least one level", levels.empty());

	Registry& registry = scene.GetRegistry();

	Entity root;
	Entity target; // gets the meshes of all levels
	DirectX::XMFLOAT4X4 targetTransform = {};
	LodComponent lod;

	for (const ModelLevel& level : levels)
	{
		const Entity levelRoot = scene.AddModelFromFile(graphics, level.path, scale);

		THROW_INTERNAL_ERROR_IF("Failed to load the model of a level of detail", levelRoot.IsNull());
		THROW_INTERNAL_ERROR_IF("Models with bones or animations can't be levels of detail", registry.Has<AnimatorComponent>(levelRoot));

		if (root.IsNull())
			root = levelRoot;

		std::vector<Entity> entities;
		CollectTree(registry, levelRoot, entities);

		LodLevel& lodLevel = lod.levels.emplace_back();
		lodLevel.minScreenSize = level.minScreenSize;

		for (const Entity entity : entities)
		{
			if (!registry.Has<MeshComponent>(entity))
				continue;

			DirectX::XMFLOAT4X4 transform;
			DirectX::XMStoreFloat4x4(&transform, TransformSystem::CalculateWorldMatrix(registry, entity));

			if (target.IsNull())
			{
				target = entity;
				targetTransform = transform;
			}

			for (unsigned int i = 0; i < 16; i++)
				THROW_INTERNAL_ERROR_IF("Nodes with meshes of levels of detail have to share one transform", std::abs((&transform._11)[i] - (&targetTransform._11)[i]) > 1e-4f);

			std::vector<Mesh>& targetMeshes = registry.Get<MeshComponent>(target).meshes;

			if (entity == target)
			{
				for (unsigned int i = 0; i < targetMeshes.size(); i++)
					lodLevel.meshes.push_back(i);

				continue;
			}

			std::vector<Mesh>& meshes = registry.Get<MeshComponent>(entity).meshes;
			std::vector<std::string>& materials = registry.Get<MaterialComponent>(entity).materials;
			std::vector<std::string>& targetMaterials = registry.Get<MaterialComponent>(target).materials;
			std::vector<MeshSource>& sources = registry.Get<MeshSourceComponent>(entity).meshes;
			std::vector<MeshSource>& targetSources = registry.Get<MeshSourceComponent>(target).meshes;

			for (size_t i = 0; i < meshes.size(); i++)
			{
				lodLevel.meshes.push_back(static_cast<unsigned int>(targetMeshes.size()));
				targetMeshes.push_back(std::move(meshes[i]));
				targetMaterials.push_back(materials[i]);
				targetSources.push_back(std::move(sources[i]));
			}

			// never initialized, so they have neither jobs nor a scene index
			registry.Remove<MeshComponent>(entity);
			registry.Remove<MaterialComponent>(entity);
			registry.Remove<MeshSourceComponent>(entity);
		}

		THROW_INTERNAL_ERROR_IF("Model of a level of detail had no meshes", lodLevel.meshes.empty());

		// the nodes of the other files are empty now
		if (levelRoot != root)
			scene.DestroyEntity(levelRoot);
	}

	registry.Add<LodComponent>(target, std::move(lod));

	return root;
}

Entity EntityFactory::CreateCamera(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, const CameraSettings* settings)
{
	CameraSettings cameraSettings = {};

	if (settings != nullptr)
		cameraSettings = *settings;
	else
		cameraSettings.aspectRatio = float(graphics.GetWidth()) / float(graphics.GetHeight());

	const Entity entity = CreateCamera(scene, position, rotation, &cameraSettings);
	Registry& registry = scene.GetRegistry();

	MeshComponent mesh;
	mesh.meshes.push_back(CameraFrustumMesh::Build(graphics, entity, cameraSettings));
	registry.Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreateCamera(Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 rotation, const CameraSettings* settings)
{
	CameraSettings cameraSettings = {};

	if (settings != nullptr)
	{
		cameraSettings = *settings;

		THROW_OBJECT_STATE_ERROR_IF("Member of camera settings was not initialized", cameraSettings.fovAngleY == 0.0f || cameraSettings.aspectRatio == 0.0f || cameraSettings.nearZ == 0.0f || cameraSettings.farZ == 0.0f);
		THROW_OBJECT_STATE_ERROR_IF("NearZ can't be the same value as FarZ", cameraSettings.nearZ == cameraSettings.farZ);
	}

	const Entity entity = scene.CreateEntity("Camera");
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetEulerRotation(rotation);
	transform.SetPosition(position);

	registry.Add<CameraComponent>(entity).settings = cameraSettings;

	FreeCameraComponent& freeCamera = registry.Add<FreeCameraComponent>(entity);
	freeCamera.pitch = rotation.x;
	freeCamera.yaw = rotation.y;

	AddSource(registry, entity, MeshSourceType::CameraFrustum);

	return entity;
}

Entity EntityFactory::CreatePointLight(Graphics& graphics, Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 color)
{
	const Entity entity = CreatePointLight(scene, position, color);
	Registry& registry = scene.GetRegistry();

	LightSphereComponent& lightSphere = registry.Get<LightSphereComponent>(entity);
	lightSphere.lightIndexConstant = LightSphereMesh::CreateLightIndexConstant();

	MeshComponent mesh;
	mesh.meshes.push_back(LightSphereMesh::Build(graphics, entity, lightSphere));
	registry.Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreatePointLight(Scene& scene, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 color)
{
	const Entity entity = scene.CreateEntity("PointLight");
	Registry& registry = scene.GetRegistry();

	registry.Get<TransformComponent>(entity).SetPosition(position);
	registry.Add<PointLightComponent>(entity).color = color;
	registry.Add<LightSphereComponent>(entity);

	AddSource(registry, entity, MeshSourceType::LightSphere);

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
	const Entity entity = CreatePrimitive(scene, material, description, position, rotation, std::move(name));

	MeshComponent mesh;
	mesh.meshes.push_back(PrimitiveMesh::Build(graphics, entity, description));
	scene.GetRegistry().Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreatePrimitive(Scene& scene, const std::string& material, const PrimitiveDescription& description, DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	const Entity entity = scene.CreateEntity(std::move(name));
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	registry.Add<PrimitiveComponent>(entity).description = description;
	registry.Add<MaterialComponent>(entity).materials = { material };
	AddSource(registry, entity, MeshSourceType::Primitive, description);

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

Entity EntityFactory::CreateMesh(Graphics& graphics, Scene& scene, const std::string& material, std::shared_ptr<const MeshGeometry> geometry,
	DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	const Entity entity = CreateMesh(scene, material, geometry, position, rotation, std::move(name));

	MeshComponent mesh;
	mesh.meshes.push_back(GeneratedMesh::Build(graphics, entity, *geometry));
	scene.GetRegistry().Add<MeshComponent>(entity, std::move(mesh));

	return entity;
}

Entity EntityFactory::CreateMesh(Scene& scene, const std::string& material, std::shared_ptr<const MeshGeometry> geometry,
	DirectX::XMFLOAT3 position, DirectX::XMFLOAT4 rotation, std::string name)
{
	THROW_INTERNAL_ERROR_IF("Tried to create a mesh without geometry", geometry == nullptr);

	const Entity entity = scene.CreateEntity(std::move(name));
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	registry.Add<MaterialComponent>(entity).materials = { material };
	registry.Add<MeshSourceComponent>(entity).meshes.push_back({ .type = MeshSourceType::Generated, .geometry = std::move(geometry) });

	return entity;
}

void EntityFactory::SetMesh(Graphics& graphics, Scene& scene, Entity entity, std::shared_ptr<const MeshGeometry> geometry)
{
	SetMesh(scene, entity, geometry);

	Registry& registry = scene.GetRegistry();

	MeshReplacementComponent replacement;
	replacement.meshes.push_back(GeneratedMesh::Build(graphics, entity, *geometry));

	// a scene which was loaded without usable geometry has no meshes to replace
	if (!registry.Has<MeshComponent>(entity))
	{
		MeshComponent mesh;
		mesh.meshes = std::move(replacement.meshes);
		registry.Add<MeshComponent>(entity, std::move(mesh));
	}
	else if (MeshReplacementComponent* pending = registry.TryGet<MeshReplacementComponent>(entity))
		*pending = std::move(replacement);
	else
		registry.Add<MeshReplacementComponent>(entity, std::move(replacement));
}

void EntityFactory::SetMesh(Scene& scene, Entity entity, std::shared_ptr<const MeshGeometry> geometry)
{
	THROW_INTERNAL_ERROR_IF("Tried to set a mesh without geometry", geometry == nullptr);
	THROW_INTERNAL_ERROR_IF("Tried to set the mesh of a destroyed entity", !scene.IsAlive(entity));

	Registry& registry = scene.GetRegistry();
	MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity);

	THROW_OBJECT_STATE_ERROR_IF("Only the mesh of an entity of CreateMesh can be replaced",
		sources == nullptr || sources->meshes.size() != 1 || sources->meshes.front().type != MeshSourceType::Generated);
	THROW_OBJECT_STATE_ERROR_IF("Meshes with levels of detail can't be replaced", registry.Has<LodComponent>(entity));

	sources->meshes.front().geometry = std::move(geometry);
}
