#include "LightSystem.h"

#include "EntityOrder.h"

#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DestroyedComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

namespace
{
	struct ShadowFace
	{
		DirectX::XMFLOAT3 rotation;
		DirectX::XMFLOAT3 up;
		DirectX::XMFLOAT3 forward;
	};

	constexpr float angle = DirectX::XM_PIDIV2;

	constexpr ShadowFace shadowFaces[6] =
	{
		{ { 0.0f,	   angle,	0.0f }, { 0.0f, 1.0f, 0.0f  }, { 0.0f, 0.0f, 1.0f } },
		{ { 0.0f,	   -angle,	0.0f }, { 0.0f, 1.0f, 0.0f  }, { 0.0f, 0.0f, 1.0f } },
		{ { -angle,	  0.0f,	0.0f }, { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } },
		{ { angle,	  0.0f,	0.0f }, { 0.0f, 0.0f, 1.0f },  { 0.0f, 0.0f, 1.0f } },
		{ { 0.0f,	   0.0f,	0.0f }, { 0.0f, 1.0f, 0.0f  }, { 0.0f, 0.0f, 1.0f } },
		{ { 2 * angle, 0.0f,	0.0f }, { 0.0f, 1.0f, 0.0f  }, { 0.0f, 0.0f, 1.0f } }
	};

	void UpdateShadowViews(PointLightComponent& light, DirectX::XMFLOAT3 position, bool forceChanged)
	{
		const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(_pi / 2.0f, 1.0f, LightSystem::shadowNearZ, LightSystem::shadowFarZ);

		bool changed = forceChanged || !IsEqual(light.shadowProjection, projection);
		light.shadowProjection = projection;

		const DirectX::XMVECTOR eye = DirectX::XMLoadFloat3(&position);

		for (size_t i = 0; i < light.shadowViews.size(); i++)
		{
			const ShadowFace& face = shadowFaces[i];

			const DirectX::XMMATRIX rotation = DirectX::XMMatrixRotationRollPitchYaw(face.rotation.x, face.rotation.y, face.rotation.z);
			const DirectX::XMVECTOR forward = DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&face.forward), rotation);
			const DirectX::XMMATRIX view = DirectX::XMMatrixLookAtLH(eye, DirectX::XMVectorAdd(forward, eye), DirectX::XMLoadFloat3(&face.up));

			changed = changed || !IsEqual(light.shadowViews[i], view);

			light.shadowViews[i] = view;
			light.shadowFrustums[i].Update(view * projection);
		}

		light.shadowChanged = changed;
	}

	DirectX::XMFLOAT3 ToView(DirectX::XMFLOAT3 position, DirectX::XMMATRIX view)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), view));

		return result;
	}

	// the +Z of the entity in the view space
	DirectX::XMFLOAT3 GetViewDirection(const TransformComponent& transform, DirectX::XMMATRIX view)
	{
		DirectX::XMVECTOR direction = DirectX::XMVector3TransformNormal(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetWorldTransform());
		direction = DirectX::XMVector3Normalize(DirectX::XMVector3TransformNormal(direction, view));

		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, direction);

		return result;
	}
}

Entity LightSystem::GetShadowLight(const Registry& registry)
{
	for (const Entity entity : GetEntitiesByAge<PointLightComponent>(registry))
		if (!registry.Has<DestroyedComponent>(entity) && registry.Get<PointLightComponent>(entity).castsShadows)
			return entity;

	return {};
}

void LightSystem::Update(Registry& registry, bool forceChanged)
{
	const std::vector<Entity> pointLights = GetEntitiesByAge<PointLightComponent>(registry);
	const std::vector<Entity> spotLights = GetEntitiesByAge<SpotLightComponent>(registry);
	const std::vector<Entity> directionalLights = GetEntitiesByAge<DirectionalLightComponent>(registry);

	THROW_INTERNAL_ERROR_IF("There were more point lights than the light buffer has slots", pointLights.size() > SceneLimits::maxPointLights);
	THROW_INTERNAL_ERROR_IF("There were more spot lights than the light buffer has slots", spotLights.size() > SceneLimits::maxSpotLights);
	THROW_INTERNAL_ERROR_IF("There were more directional lights than the scene supports", directionalLights.size() > SceneLimits::maxDirectionalLights);

	for (unsigned int i = 0; i < spotLights.size(); i++)
		registry.Get<SpotLightComponent>(spotLights[i]).lightIndex = i;

	for (unsigned int i = 0; i < directionalLights.size(); i++)
		registry.Get<DirectionalLightComponent>(directionalLights[i]).lightIndex = i;

	const Entity shadowLight = GetShadowLight(registry);

	for (unsigned int i = 0; i < pointLights.size(); i++)
	{
		PointLightComponent& light = registry.Get<PointLightComponent>(pointLights[i]);

		light.lightIndex = i;
		light.shadowChanged = false;

		if (pointLights[i] == shadowLight)
		{
			light.shadowCameraIndex = SceneLimits::maxCameras;

			UpdateShadowViews(light, registry.Get<TransformComponent>(pointLights[i]).GetWorldPosition(), forceChanged);
		}

		const LightSphereComponent* lightSphere = registry.TryGet<LightSphereComponent>(pointLights[i]);

		if (lightSphere == nullptr || lightSphere->lightIndexConstant == nullptr)
			continue;

		int* sphereLightIndex = lightSphere->lightIndexConstant->GetData().Get<DynamicConstantBuffer::ElementType::Int>("pointLightIndex");

		if (*sphereLightIndex != static_cast<int>(i))
		{
			*sphereLightIndex = static_cast<int>(i);
			lightSphere->lightIndexConstant->SetUpdated(true);
		}
	}
}

void LightSystem::WriteLighting(const Registry& registry, Entity activeCamera, const AmbientLight& ambient, LightingData& lighting)
{
	const DirectX::XMMATRIX view = registry.Get<CameraComponent>(activeCamera).view;

	SceneLightingData& scene = lighting.scene;

	scene = {};
	scene.ambientSky = ambient.sky;
	scene.ambientGround = ambient.ground;
	// shaders read matrices by columns, so these need no transpose
	DirectX::XMStoreFloat4x4(&scene.inverseView, DirectX::XMMatrixInverse(nullptr, view));

	lighting.pointLights.assign(registry.Count<PointLightComponent>(), {});
	lighting.spotLights.assign(registry.Count<SpotLightComponent>(), {});

	scene.pointLightCount = static_cast<std::uint32_t>(lighting.pointLights.size());
	scene.spotLightCount = static_cast<std::uint32_t>(lighting.spotLights.size());
	scene.directionalLightCount = static_cast<std::uint32_t>(registry.Count<DirectionalLightComponent>());

	const Entity shadowLight = GetShadowLight(registry);

	registry.ForEach<PointLightComponent, TransformComponent>([&](Entity entity, const PointLightComponent& light, const TransformComponent& transform)
		{
			PointLightData& data = lighting.pointLights.at(light.lightIndex);

			data.position = ToView(transform.GetWorldPosition(), view);
			data.range = light.range;
			data.color = light.color;
			data.attenuationQuadratic = light.attenuationQuadratic;
			data.attenuationLinear = light.attenuationLinear;
			data.attenuationConstant = light.attenuationConstant;
			data.nearZ = shadowNearZ;
			data.farZ = shadowFarZ;

			if (entity == shadowLight)
				scene.shadowPointLightIndex = static_cast<std::int32_t>(light.lightIndex);
		});

	registry.ForEach<SpotLightComponent, TransformComponent>([&](Entity, const SpotLightComponent& light, const TransformComponent& transform)
		{
			SpotLightData& data = lighting.spotLights.at(light.lightIndex);

			data.position = ToView(transform.GetWorldPosition(), view);
			data.range = light.range;
			data.color = light.color;
			data.attenuationQuadratic = light.attenuationQuadratic;
			data.direction = GetViewDirection(transform, view);
			data.attenuationLinear = light.attenuationLinear;
			data.attenuationConstant = light.attenuationConstant;
			data.cosInnerAngle = std::cos(light.innerAngle);
			data.cosOuterAngle = std::cos(light.outerAngle);
		});

	registry.ForEach<DirectionalLightComponent, TransformComponent>([&](Entity, const DirectionalLightComponent& light, const TransformComponent& transform)
		{
			DirectionalLightData& data = scene.directionalLights.at(light.lightIndex);

			data.direction = GetViewDirection(transform, view);
			data.color = light.color;
		});
}

void LightSystem::WriteShadowCameras(const Registry& registry, DynamicConstantBuffer::ArrayData& cameraArray)
{
	const PointLightComponent* light = registry.TryGet<PointLightComponent>(GetShadowLight(registry));

	if (light == nullptr)
		return;

	for (unsigned int face = 0; face < light->shadowViews.size(); face++)
	{
		*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(light->shadowCameraIndex + face, "view") = light->shadowViews[face];
		*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(light->shadowCameraIndex + face, "projection") = light->shadowProjection;
	}
}
