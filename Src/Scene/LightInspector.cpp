#include "LightInspector.h"

#include "Ecs/Registry.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/TransformComponent.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace
{
	// light colors go far above 1. The picker is disabled, since it would limit them to that
	void DrawColor(DirectX::XMFLOAT3& color)
	{
		ImGui::ColorEdit3("diffuseColor", &color.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoPicker);
	}

	template<class T>
	void DrawFalloff(T& light)
	{
		ImGui::SliderFloat("attenuationQuadratic", &light.attenuationQuadratic, 0.001f, 1.8f, "%.3f");
		ImGui::SliderFloat("attenuationLinear", &light.attenuationLinear, 0.0001f, 1.0f, "%.5f");
		ImGui::SliderFloat("attenuationConstant", &light.attenuationConstant, 0.000001f, 1.0f, "%.6f");
		ImGui::SliderFloat("range", &light.range, 0.1f, 400.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
	}

	// rotation as the direction of the light, relative to the parent. Roll doesn't matter for lights
	void DrawDirection(TransformComponent& transform)
	{
		DirectX::XMFLOAT3 forward;
		DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetQuaternionRotation()));

		float pitch = std::asin(std::clamp(-forward.y, -1.0f, 1.0f));
		float yaw = std::atan2(forward.x, forward.z);

		bool changed = ImGui::SliderAngle("pitch", &pitch, -89.0f, 89.0f);
		changed |= ImGui::SliderAngle("yaw", &yaw, -180.0f, 180.0f);

		if (changed)
			transform.SetEulerRotation({ pitch, yaw, 0.0f });
	}
}

void LightInspector::Draw(Registry& registry, Entity entity)
{
	if (PointLightComponent* light = registry.TryGet<PointLightComponent>(entity))
	{
		ImGui::PushID("PointLight");
		DrawColor(light->color);
		DrawFalloff(*light);
		ImGui::Checkbox("castsShadows", &light->castsShadows);
		ImGui::InputInt("shadowPriority", &light->shadowPriority);
		ImGui::PopID();
	}

	if (SpotLightComponent* light = registry.TryGet<SpotLightComponent>(entity))
	{
		ImGui::PushID("SpotLight");
		ImGui::Text("Spot light");
		DrawColor(light->color);
		DrawFalloff(*light);
		ImGui::SliderAngle("innerAngle", &light->innerAngle, 0.0f, 89.0f);
		ImGui::SliderAngle("outerAngle", &light->outerAngle, 1.0f, 89.0f);
		light->innerAngle = std::min(light->innerAngle, light->outerAngle);
		ImGui::Checkbox("castsShadows", &light->castsShadows);
		ImGui::InputInt("shadowPriority", &light->shadowPriority);
		DrawDirection(registry.Get<TransformComponent>(entity));
		ImGui::PopID();
	}

	if (DirectionalLightComponent* light = registry.TryGet<DirectionalLightComponent>(entity))
	{
		ImGui::PushID("DirectionalLight");
		ImGui::Text("Directional light");
		DrawColor(light->color);
		ImGui::Checkbox("castsShadows", &light->castsShadows);
		ImGui::DragFloat("shadowDistance", &light->shadowDistance, 1.0f, 1.0f, 1000.0f);
		DrawDirection(registry.Get<TransformComponent>(entity));
		ImGui::PopID();
	}
}
