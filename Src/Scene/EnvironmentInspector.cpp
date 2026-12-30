#include "EnvironmentInspector.h"

#include "SceneEnvironment.h"

#include <imgui.h>

namespace
{
	void DrawColor(const char* label, DirectX::XMFLOAT3& color)
	{
		ImGui::ColorEdit3(label, &color.x, ImGuiColorEditFlags_Float);
	}
}

void EnvironmentInspector::Draw(SceneEnvironment& environment)
{
	if (!ImGui::CollapsingHeader("Environment"))
		return;

	ImGui::PushID("Environment");

	DrawColor("ambientSky", environment.ambientSky);
	DrawColor("ambientGround", environment.ambientGround);

	FogSettings& fog = environment.fog;
	ImGui::Checkbox("fog", &fog.enabled);
	DrawColor("fogColor", fog.color);
	ImGui::SliderFloat("fogDensity", &fog.density, 0.0f, 0.2f, "%.4f", ImGuiSliderFlags_Logarithmic);
	ImGui::SliderFloat("fogStartDistance", &fog.startDistance, 0.0f, 200.0f, "%.1f");
	ImGui::SliderFloat("fogHeightFalloff", &fog.heightFalloff, 0.0f, 1.0f, "%.3f");

	SkySettings& sky = environment.sky;
	int mode = static_cast<int>(sky.mode);

	if (ImGui::Combo("sky", &mode, "Texture\0Gradient\0"))
		sky.mode = static_cast<SkyMode>(mode);

	if (sky.mode == SkyMode::Gradient)
	{
		DrawColor("zenith", sky.zenith);
		DrawColor("horizon", sky.horizon);
		DrawColor("ground", sky.ground);
		DrawColor("sunColor", sky.sunColor);
		ImGui::SliderFloat("sunDiscSize", &sky.sunDiscSize, 0.0f, 0.1f, "%.3f");
		ImGui::SliderFloat("sunGlow", &sky.sunGlow, 0.0f, 1.0f);
		DrawColor("moonColor", sky.moonColor);
		ImGui::SliderFloat("moonDiscSize", &sky.moonDiscSize, 0.0f, 0.1f, "%.3f");
		ImGui::SliderFloat("starAmount", &sky.starAmount, 0.0f, 1.0f);
	}

	ImGui::PopID();
}
