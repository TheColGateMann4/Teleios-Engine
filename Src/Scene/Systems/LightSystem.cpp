#include "LightSystem.h"

#include "EntityOrder.h"

#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/PointLightComponent.h"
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
}

void LightSystem::Update(Registry& registry, unsigned int firstCameraSlot, bool forceChanged)
{
	const std::vector<Entity> lights = GetEntitiesByAge<PointLightComponent>(registry);

	THROW_INTERNAL_ERROR_IF("There were more point lights than the light buffer has slots", lights.size() > SceneLimits::maxPointLights);
	THROW_INTERNAL_ERROR_IF("Cameras and point lights need more slots than the camera buffer has", firstCameraSlot + 6 * lights.size() > SceneLimits::maxCameraSlots);

	for (unsigned int i = 0; i < lights.size(); i++)
	{
		PointLightComponent& light = registry.Get<PointLightComponent>(lights[i]);

		light.lightIndex = i;
		light.shadowCameraIndex = firstCameraSlot + 6 * i;

		UpdateShadowViews(light, registry.Get<TransformComponent>(lights[i]).GetWorldPosition(), forceChanged);

		const LightSphereComponent* lightSphere = registry.TryGet<LightSphereComponent>(lights[i]);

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

void LightSystem::WriteBuffers(const Registry& registry, Entity activeCamera, DynamicConstantBuffer::ArrayData& lightArray, DynamicConstantBuffer::ArrayData& cameraArray)
{
	// attenuation of 1 and valid planes, so a slot without a light stays dark instead of dividing by zero
	for (unsigned int i = 0; i < SceneLimits::maxPointLights; i++)
	{
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float3>(i, "lightPosition") = { 0.0f, 0.0f, 0.0f };
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float3>(i, "diffuseColor") = { 0.0f, 0.0f, 0.0f };
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationQuadratic") = 0.0f;
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationLinear") = 0.0f;
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationConstant") = 1.0f;
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "nearZ") = shadowNearZ;
		*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "farZ") = shadowFarZ;
	}

	const DirectX::XMMATRIX activeView = registry.Get<CameraComponent>(activeCamera).view;

	registry.ForEach<PointLightComponent, TransformComponent>([&](Entity, const PointLightComponent& light, const TransformComponent& transform)
		{
			const unsigned int i = light.lightIndex;
			const DirectX::XMFLOAT3 position = transform.GetWorldPosition();

			DirectX::XMFLOAT3 viewPosition;
			DirectX::XMStoreFloat3(&viewPosition, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), activeView));

			*lightArray.Get<DynamicConstantBuffer::ElementType::Float3>(i, "lightPosition") = viewPosition;
			*lightArray.Get<DynamicConstantBuffer::ElementType::Float3>(i, "diffuseColor") = light.color;
			*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationQuadratic") = light.attenuationQuadratic;
			*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationLinear") = light.attenuationLinear;
			*lightArray.Get<DynamicConstantBuffer::ElementType::Float>(i, "attenuationConstant") = light.attenuationConstant;

			for (unsigned int face = 0; face < light.shadowViews.size(); face++)
			{
				*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(light.shadowCameraIndex + face, "view") = light.shadowViews[face];
				*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(light.shadowCameraIndex + face, "projection") = light.shadowProjection;
			}
		});
}
