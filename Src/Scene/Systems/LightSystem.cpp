#include "LightSystem.h"

#include "EntityOrder.h"
#include "ShadowSelection.h"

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

#include <algorithm>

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

	// nothing farther than the range is lit, so casters there don't matter
	float GetShadowFarZ(float range)
	{
		return std::clamp(range, 2.0f * LightSystem::shadowNearZ, LightSystem::shadowFarZ);
	}

	void UpdateShadowViews(PointLightComponent& light, DirectX::XMFLOAT3 position, bool forceChanged)
	{
		const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(_pi / 2.0f, 1.0f, LightSystem::shadowNearZ, GetShadowFarZ(light.range));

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

	// the +Z of the entity in the world
	DirectX::XMVECTOR GetWorldDirection(const TransformComponent& transform)
	{
		return DirectX::XMVector3Normalize(DirectX::XMVector3TransformNormal(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetWorldTransform()));
	}

	// the +Z of the entity in the view space
	DirectX::XMFLOAT3 GetViewDirection(const TransformComponent& transform, DirectX::XMMATRIX view)
	{
		const DirectX::XMVECTOR direction = DirectX::XMVector3Normalize(DirectX::XMVector3TransformNormal(GetWorldDirection(transform), view));

		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, direction);

		return result;
	}

	void UpdateSpotShadowView(SpotLightComponent& light, const TransformComponent& transform)
	{
		const DirectX::XMFLOAT3 position = transform.GetWorldPosition();
		const DirectX::XMVECTOR direction = GetWorldDirection(transform);
		const DirectX::XMVECTOR up = std::abs(DirectX::XMVectorGetY(direction)) > 0.99f ? DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f) : DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

		light.shadowView = DirectX::XMMatrixLookToLH(DirectX::XMLoadFloat3(&position), direction, up);
		light.shadowProjection = DirectX::XMMatrixPerspectiveFovLH(std::clamp(2.0f * light.outerAngle, 0.02f, 3.1f), 1.0f, LightSystem::shadowNearZ, GetShadowFarZ(light.range));
	}

	// which of the lights get the maps, kept in their shadowSlot
	template<class T>
	void AssignShadowSlots(Registry& registry, const std::vector<Entity>& lights, unsigned int slotCount, DirectX::XMFLOAT3 cameraPosition)
	{
		std::vector<ShadowSelection::Candidate> candidates;
		std::vector<std::uint64_t> slots(slotCount, ShadowSelection::noLight);

		for (const Entity entity : lights)
		{
			const T& light = registry.Get<T>(entity);

			if (registry.Has<DestroyedComponent>(entity) || !light.castsShadows)
				continue;

			const std::uint64_t id = registry.Get<IdComponent>(entity).id;
			const DirectX::XMFLOAT3 position = registry.Get<TransformComponent>(entity).GetWorldPosition();
			const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat3(&cameraPosition));

			candidates.push_back({ id, light.shadowPriority, DirectX::XMVectorGetX(DirectX::XMVector3Length(offset)) - light.range });

			if (light.shadowSlot >= 0 && light.shadowSlot < static_cast<int>(slotCount))
				slots[static_cast<size_t>(light.shadowSlot)] = id;
		}

		ShadowSelection::Select(candidates, slots);

		for (const Entity entity : lights)
		{
			const auto found = std::find(slots.begin(), slots.end(), registry.Get<IdComponent>(entity).id);

			registry.Get<T>(entity).shadowSlot = found == slots.end() ? -1 : static_cast<int>(found - slots.begin());
		}
	}

	// the brightest one which casts shadows gets the cascades, of equally bright ones the oldest
	Entity GetCascadeLight(const Registry& registry, const std::vector<Entity>& lights)
	{
		Entity result;
		float brightest = -1.0f;

		for (const Entity entity : lights)
		{
			const DirectionalLightComponent& light = registry.Get<DirectionalLightComponent>(entity);

			if (registry.Has<DestroyedComponent>(entity) || !light.castsShadows)
				continue;

			const float brightness = 0.2126f * light.color.x + 0.7152f * light.color.y + 0.0722f * light.color.z;

			if (brightness > brightest)
			{
				result = entity;
				brightest = brightness;
			}
		}

		return result;
	}

	DirectX::XMFLOAT4X4 ToShadowClip(DirectX::XMMATRIX inverseCameraView, DirectX::XMMATRIX view, DirectX::XMMATRIX projection)
	{
		DirectX::XMFLOAT4X4 result;
		DirectX::XMStoreFloat4x4(&result, inverseCameraView * view * projection);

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

void LightSystem::Update(Registry& registry, bool forceChanged, Entity activeCamera)
{
	const std::vector<Entity> pointLights = GetEntitiesByAge<PointLightComponent>(registry);
	const std::vector<Entity> spotLights = GetEntitiesByAge<SpotLightComponent>(registry);
	const std::vector<Entity> directionalLights = GetEntitiesByAge<DirectionalLightComponent>(registry);

	THROW_INTERNAL_ERROR_IF("There were more point lights than the light buffer has slots", pointLights.size() > SceneLimits::maxPointLights);
	THROW_INTERNAL_ERROR_IF("There were more spot lights than the light buffer has slots", spotLights.size() > SceneLimits::maxSpotLights);
	THROW_INTERNAL_ERROR_IF("There were more directional lights than the scene supports", directionalLights.size() > SceneLimits::maxDirectionalLights);

	const DirectX::XMFLOAT3 cameraPosition = activeCamera.IsNull() ? DirectX::XMFLOAT3{} : registry.Get<TransformComponent>(activeCamera).GetWorldPosition();

	AssignShadowSlots<PointLightComponent>(registry, pointLights, SceneLimits::maxPointShadows, cameraPosition);
	AssignShadowSlots<SpotLightComponent>(registry, spotLights, SceneLimits::maxSpotShadows, cameraPosition);

	for (unsigned int i = 0; i < spotLights.size(); i++)
	{
		SpotLightComponent& light = registry.Get<SpotLightComponent>(spotLights[i]);

		light.lightIndex = i;

		if (light.shadowSlot >= 0)
			UpdateSpotShadowView(light, registry.Get<TransformComponent>(spotLights[i]));
	}

	const Entity cascadeLight = activeCamera.IsNull() ? Entity{} : GetCascadeLight(registry, directionalLights);

	for (unsigned int i = 0; i < directionalLights.size(); i++)
	{
		DirectionalLightComponent& light = registry.Get<DirectionalLightComponent>(directionalLights[i]);

		light.lightIndex = i;
		light.hasCascades = !cascadeLight.IsNull() && directionalLights[i] == cascadeLight;

		if (!light.hasCascades)
			continue;

		const CameraComponent& camera = registry.Get<CameraComponent>(activeCamera);

		ShadowCascades::Settings settings;
		settings.cameraWorld = DirectX::XMMatrixInverse(nullptr, camera.view);
		settings.fovAngleY = camera.settings.fovAngleY;
		settings.aspectRatio = camera.settings.aspectRatio;
		settings.nearZ = camera.settings.nearZ;
		settings.farZ = camera.settings.farZ;
		settings.shadowDistance = light.shadowDistance;
		DirectX::XMStoreFloat3(&settings.lightDirection, GetWorldDirection(registry.Get<TransformComponent>(directionalLights[i])));

		light.cascades = ShadowCascades::Calculate(settings);
	}

	for (unsigned int i = 0; i < pointLights.size(); i++)
	{
		PointLightComponent& light = registry.Get<PointLightComponent>(pointLights[i]);

		light.lightIndex = i;
		light.shadowChanged = false;

		if (light.shadowSlot >= 0)
		{
			light.shadowCameraIndex = SceneLimits::firstPointShadowSlot + 6 * static_cast<unsigned int>(light.shadowSlot);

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

void LightSystem::WriteLighting(const Registry& registry, Entity activeCamera, const SceneEnvironment& environment, LightingData& lighting)
{
	const DirectX::XMMATRIX view = registry.Get<CameraComponent>(activeCamera).view;

	SceneLightingData& scene = lighting.scene;

	scene = {};
	scene.ambientSky = environment.ambientSky;
	scene.ambientGround = environment.ambientGround;

	const FogSettings& fog = environment.fog;
	scene.fogColor = fog.color;
	scene.fogDensity = fog.enabled ? std::max(fog.density, 0.0f) : 0.0f;
	scene.fogStartDistance = std::max(fog.startDistance, 0.0f);
	scene.fogHeightFalloff = std::max(fog.heightFalloff, 0.0f);

	const SkySettings& sky = environment.sky;
	scene.skyMode = static_cast<std::uint32_t>(sky.mode);
	scene.starAmount = sky.starAmount;
	scene.skyZenith = sky.zenith;
	scene.skyHorizon = sky.horizon;
	scene.skyGround = sky.ground;
	scene.sunDiscColor = sky.sunColor;
	scene.sunDiscSize = sky.sunDiscSize;
	scene.sunGlow = sky.sunGlow;
	scene.moonDiscColor = sky.moonColor;
	scene.moonDiscSize = sky.moonDiscSize;

	// shaders read matrices by columns, so these need no transpose
	const DirectX::XMMATRIX inverseView = DirectX::XMMatrixInverse(nullptr, view);
	DirectX::XMStoreFloat4x4(&scene.inverseView, inverseView);

	lighting.pointLights.assign(registry.Count<PointLightComponent>(), {});
	lighting.spotLights.assign(registry.Count<SpotLightComponent>(), {});

	scene.pointLightCount = static_cast<std::uint32_t>(lighting.pointLights.size());
	scene.spotLightCount = static_cast<std::uint32_t>(lighting.spotLights.size());
	scene.directionalLightCount = static_cast<std::uint32_t>(registry.Count<DirectionalLightComponent>());

	std::uint64_t oldestShadowed = UINT64_MAX;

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
			data.farZ = GetShadowFarZ(light.range);
			data.shadowIndex = light.shadowSlot;

			if (light.shadowSlot >= 0 && registry.Get<IdComponent>(entity).id < oldestShadowed)
			{
				oldestShadowed = registry.Get<IdComponent>(entity).id;
				scene.shadowPointLightIndex = static_cast<std::int32_t>(light.lightIndex);
			}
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
			data.shadowIndex = light.shadowSlot;

			if (light.shadowSlot >= 0)
				scene.spotShadows.at(static_cast<size_t>(light.shadowSlot)) = ToShadowClip(inverseView, light.shadowView, light.shadowProjection);
		});

	registry.ForEach<DirectionalLightComponent, TransformComponent>([&](Entity, const DirectionalLightComponent& light, const TransformComponent& transform)
		{
			DirectionalLightData& data = scene.directionalLights.at(light.lightIndex);

			data.direction = GetViewDirection(transform, view);
			data.color = light.color;

			if (!light.hasCascades)
				return;

			data.shadowIndex = 0;

			for (unsigned int i = 0; i < SceneLimits::cascadeCount; i++)
			{
				const ShadowCascades::Cascade& cascade = light.cascades[i];

				scene.cascadeShadows[i] = ToShadowClip(inverseView, cascade.view, cascade.projection);
				scene.cascadeEnds[i] = cascade.end;
				scene.cascadeTexelSizes[i] = cascade.texelSize;
			}
		});
}

void LightSystem::GetShadowViews(const Registry& registry, std::vector<ShadowView>& views)
{
	views.clear();

	const auto add = [&](ShadowMapType type, unsigned int slice, unsigned int cameraIndex, DirectX::XMMATRIX view, DirectX::XMMATRIX projection)
		{
			ShadowView& shadowView = views.emplace_back(ShadowView{ type, slice, cameraIndex, view, projection });
			shadowView.frustum.Update(view * projection);
		};

	registry.ForEach<PointLightComponent>([&](Entity, const PointLightComponent& light)
		{
			if (light.shadowSlot >= 0)
				for (unsigned int face = 0; face < light.shadowViews.size(); face++)
					add(ShadowMapType::pointCube, 6 * static_cast<unsigned int>(light.shadowSlot) + face, light.shadowCameraIndex + face, light.shadowViews[face], light.shadowProjection);
		});

	registry.ForEach<DirectionalLightComponent>([&](Entity, const DirectionalLightComponent& light)
		{
			if (light.hasCascades)
				for (unsigned int i = 0; i < SceneLimits::cascadeCount; i++)
					add(ShadowMapType::cascade, i, SceneLimits::firstCascadeSlot + i, light.cascades[i].view, light.cascades[i].projection);
		});

	registry.ForEach<SpotLightComponent>([&](Entity, const SpotLightComponent& light)
		{
			if (light.shadowSlot >= 0)
				add(ShadowMapType::spot, static_cast<unsigned int>(light.shadowSlot), SceneLimits::firstSpotShadowSlot + static_cast<unsigned int>(light.shadowSlot), light.shadowView, light.shadowProjection);
		});

	// the order of the registry can change, that of the slots doesn't
	std::sort(views.begin(), views.end(), [](const ShadowView& first, const ShadowView& second) { return first.cameraIndex < second.cameraIndex; });
}

void LightSystem::WriteShadowCameras(const std::vector<ShadowView>& views, DynamicConstantBuffer::ArrayData& cameraArray)
{
	for (const ShadowView& view : views)
	{
		*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(view.cameraIndex, "view") = view.view;
		*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(view.cameraIndex, "projection") = view.projection;
	}
}
