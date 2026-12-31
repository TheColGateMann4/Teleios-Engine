#include "PostProcessInspector.h"

#include "PostProcessSettings.h"

#include <imgui.h>

void PostProcessInspector::Draw(PostProcessSettings& settings)
{
	if (!ImGui::CollapsingHeader("Post-processing"))
		return;

	ImGui::PushID("Post-processing");

	ImGui::SliderFloat("exposure", &settings.exposure, -6.0f, 6.0f, "%.2f stops");

	int toneMapping = static_cast<int>(settings.toneMapping);

	if (ImGui::Combo("toneMapping", &toneMapping, "None\0ACES\0Reinhard\0Neutral\0"))
		settings.toneMapping = static_cast<ToneMapping>(toneMapping);

	ImGui::Checkbox("srgbOutput", &settings.srgbOutput);

	ImGui::SliderFloat("contrast", &settings.contrast, 0.5f, 1.5f);
	ImGui::SliderFloat("saturation", &settings.saturation, 0.0f, 2.0f);
	ImGui::ColorEdit3("colorFilter", &settings.colorFilter.x, ImGuiColorEditFlags_Float);

	ImGui::SliderFloat("vignetteStrength", &settings.vignetteStrength, 0.0f, 1.0f);
	ImGui::SliderFloat("vignetteRadius", &settings.vignetteRadius, 0.0f, 1.0f);
	ImGui::SliderFloat("vignetteSoftness", &settings.vignetteSoftness, 0.0f, 1.0f);

	BloomSettings& bloom = settings.bloom;
	ImGui::Checkbox("bloom", &bloom.enabled);
	ImGui::SliderFloat("bloomThreshold", &bloom.threshold, 0.0f, 10.0f);
	ImGui::SliderFloat("bloomKnee", &bloom.knee, 0.0f, 2.0f);
	ImGui::SliderFloat("bloomIntensity", &bloom.intensity, 0.0f, 1.0f, "%.3f");
	ImGui::SliderFloat("bloomScatter", &bloom.scatter, 0.0f, 1.0f);

	AmbientOcclusionSettings& ambientOcclusion = settings.ambientOcclusion;
	ImGui::Checkbox("ambientOcclusion", &ambientOcclusion.enabled);
	ImGui::SliderFloat("occlusionRadius", &ambientOcclusion.radius, 0.05f, 3.0f, "%.2f m");
	ImGui::SliderFloat("occlusionIntensity", &ambientOcclusion.intensity, 0.0f, 3.0f);
	ImGui::SliderFloat("occlusionPower", &ambientOcclusion.power, 0.5f, 4.0f);
	ImGui::SliderFloat("occlusionFadeDistance", &ambientOcclusion.fadeDistance, 10.0f, 400.0f, "%.0f");

	ImGui::PopID();
}
