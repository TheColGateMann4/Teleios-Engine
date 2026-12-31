#include "UpscalingInspector.h"

#include "Scene.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Upscaling/Upscaler.h"
#include "Graphics/Upscaling/UpscalingMath.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
	constexpr ImVec4 warningColor = { 1.0f, 0.75f, 0.2f, 1.0f };

	const char* GetReason(UpscalerSupport support)
	{
		switch (support)
		{
			case UpscalerSupport::Supported: return "supported";
			case UpscalerSupport::WrongAdapter: return "the graphics card can't run it";
			case UpscalerSupport::OutdatedDriver: return "the graphics driver is too old";
			case UpscalerSupport::OutdatedSystem: return "Windows is too old";
			case UpscalerSupport::MissingRuntime: return "its runtime is missing";
			case UpscalerSupport::Failed:
			default: return "it couldn't be started";
		}
	}

	const char* GetRemark(DlssPreset preset)
	{
		switch (preset)
		{
			case DlssPreset::Default: return "chosen by the SDK for the quality";
			case DlssPreset::E: return "convolutional model, deprecated, about a third of the cost of K";
			case DlssPreset::F: return "convolutional model, deprecated";
			case DlssPreset::J: return "first transformer model";
			case DlssPreset::K: return "transformer model, default of NativeAA, Quality and Balanced";
			case DlssPreset::L: return "newer and slower before RTX 40, default of UltraPerformance, always measures the exposure itself";
			case DlssPreset::M: return "newer and slower before RTX 40, default of Performance, always measures the exposure itself";
			case DlssPreset::Count:
			default: return "";
		}
	}

	void DrawUpscalerCombo(Graphics& graphics, UpscalerSettings& settings)
	{
		if (!ImGui::BeginCombo("upscaler", GetName(settings.type)))
			return;

		for (int i = 0; i < static_cast<int>(UpscalerType::Count); i++)
		{
			const UpscalerType type = static_cast<UpscalerType>(i);

			// the first question for a type can take a while, so it is only asked for the open list
			const UpscalerSupport support = graphics.GetUpscaling().GetSupport(graphics, type);
			const bool isSupported = support == UpscalerSupport::Supported;

			if (ImGui::Selectable(GetName(type), type == settings.type, isSupported ? 0 : ImGuiSelectableFlags_Disabled))
				settings.type = type;

			if (!isSupported && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("%s", GetReason(support));
		}

		ImGui::EndCombo();
	}

	// "Quality (1707 x 960)", and what Auto stands for
	std::string GetQualityLabel(Graphics& graphics, UpscalerQuality quality, const std::optional<UpscalerResolution>& resolution)
	{
		std::string label = GetName(quality);

		if (quality == UpscalerQuality::Auto)
			label += std::string(": ") + GetName(UpscalingMath::ResolveQuality(quality, graphics.GetHeight()));

		if (resolution)
			label += " (" + std::to_string(resolution->optimal.x) + " x " + std::to_string(resolution->optimal.y) + ")";

		return label;
	}

	void DrawQualityCombo(Graphics& graphics, UpscalerSettings& settings)
	{
		UpscalingSystem& upscaling = graphics.GetUpscaling();

		const std::string preview = GetQualityLabel(graphics, settings.quality, upscaling.GetResolution(settings.quality));

		if (!ImGui::BeginCombo("quality", preview.c_str()))
			return;

		std::array<std::optional<UpscalerResolution>, static_cast<size_t>(UpscalerQuality::Count)> resolutions;

		for (size_t i = 0; i < resolutions.size(); i++)
			resolutions[i] = upscaling.GetResolution(static_cast<UpscalerQuality>(i));

		// without an upscaler there are no sizes at all, then nothing is known to be missing
		const bool areSizesKnown = std::ranges::any_of(resolutions, [](const auto& resolution) { return resolution.has_value(); });

		for (size_t i = 0; i < resolutions.size(); i++)
		{
			const UpscalerQuality quality = static_cast<UpscalerQuality>(i);
			const std::string label = GetQualityLabel(graphics, quality, resolutions[i]);
			const bool isOffered = !areSizesKnown || resolutions[i].has_value();

			if (ImGui::Selectable(label.c_str(), quality == settings.quality, isOffered ? 0 : ImGuiSelectableFlags_Disabled))
				settings.quality = quality;
		}

		ImGui::EndCombo();
	}

	// every change of the scale creates the targets again, so a dragged value is applied when it is released
	void DrawRenderScale(Graphics& graphics, UpscalerSettings& settings)
	{
		static std::optional<float> draggedScale;

		const std::optional<UpscalerResolution> resolution = graphics.GetUpscaling().GetResolution(settings.quality);
		const float outputWidth = static_cast<float>((std::max)(graphics.GetWidth(), 1u));

		float minimum = 0.0f;
		float maximum = 1.0f;
		bool isFixed = false;

		if (resolution)
		{
			minimum = static_cast<float>(resolution->minimum.x) / outputWidth;
			maximum = static_cast<float>(resolution->maximum.x) / outputWidth;
			isFixed = resolution->minimum.x == resolution->maximum.x && resolution->minimum.y == resolution->maximum.y;
		}

		bool isCustom = settings.renderScale > 0.0f;

		ImGui::BeginDisabled(!isCustom && (!resolution || isFixed));

		if (ImGui::Checkbox("custom render scale", &isCustom))
			settings.renderScale = isCustom && resolution ? static_cast<float>(resolution->optimal.x) / outputWidth : 0.0f;

		ImGui::EndDisabled();

		if (!isCustom)
			return;

		float scale = draggedScale.value_or(settings.renderScale);

		ImGui::BeginDisabled(!resolution || isFixed);

		if (ImGui::SliderFloat("render scale", &scale, minimum, maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp))
			draggedScale = scale;

		if (ImGui::IsItemDeactivatedAfterEdit() && draggedScale)
			settings.renderScale = *draggedScale;

		if (!ImGui::IsItemActive())
			draggedScale.reset();

		ImGui::EndDisabled();
	}

	void DrawDlssPresets(Graphics& graphics, DlssSettings& settings)
	{
		if (!ImGui::TreeNode("DLSS presets"))
			return;

		const std::optional<UpscalerQuality> activeQuality = graphics.GetUpscaling().GetActiveQuality();

		for (int i = static_cast<int>(UpscalerQuality::NativeAA); i < static_cast<int>(UpscalerQuality::Count); i++)
		{
			const UpscalerQuality quality = static_cast<UpscalerQuality>(i);
			DlssPreset& preset = settings.presets[DlssSettings::GetPresetIndex(quality)];

			std::string label = GetName(quality);

			if (quality == activeQuality)
				label += " (active)";

			// the id stays when the label gets its mark
			label += std::string("###") + GetName(quality);

			const bool isOpen = ImGui::BeginCombo(label.c_str(), GetName(preset));

			if (!isOpen)
			{
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", GetRemark(preset));

				continue;
			}

			for (int j = 0; j < static_cast<int>(DlssPreset::Count); j++)
			{
				const DlssPreset option = static_cast<DlssPreset>(j);

				if (ImGui::Selectable(GetName(option), option == preset))
					preset = option;

				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", GetRemark(option));
			}

			ImGui::EndCombo();
		}

		ImGui::TreePop();
	}

	void DrawJitter(UpscalerSettings& settings)
	{
		bool isAutomatic = settings.jitterPhases == 0;

		if (ImGui::Checkbox("automatic jitter phases", &isAutomatic))
			settings.jitterPhases = isAutomatic ? 0 : settings.basePhaseCount;

		if (isAutomatic)
		{
			int basePhaseCount = static_cast<int>(settings.basePhaseCount);

			if (ImGui::SliderInt("base phase count", &basePhaseCount, 1, 64, "%d", ImGuiSliderFlags_AlwaysClamp))
				settings.basePhaseCount = static_cast<unsigned int>(basePhaseCount);
		}
		else
		{
			int phases = static_cast<int>(settings.jitterPhases);

			if (ImGui::InputInt("jitter phases", &phases))
				settings.jitterPhases = static_cast<unsigned int>(std::clamp(phases, 1, 1024));
		}
	}

	void DrawState(Graphics& graphics, const UpscalerSettings& settings)
	{
		UpscalingSystem& upscaling = graphics.GetUpscaling();

		const std::string& status = upscaling.GetStatusText();

		if (!status.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, warningColor);
			ImGui::TextWrapped("%s", status.c_str());
			ImGui::PopStyleColor();
		}

		const DirectX::XMUINT2 renderSize = { graphics.GetRenderWidth(), graphics.GetRenderHeight() };
		const DirectX::XMUINT2 outputSize = { graphics.GetWidth(), graphics.GetHeight() };

		ImGui::Text("Render size: %u x %u (%.1f%%)", renderSize.x, renderSize.y, 100.0f * static_cast<float>(renderSize.x) / static_cast<float>((std::max)(outputSize.x, 1u)));
		ImGui::Text("Output size: %u x %u", outputSize.x, outputSize.y);
		ImGui::Text("Mip bias: %.2f", graphics.GetTemporalState().mipBias);

		Upscaler* const upscaler = upscaling.GetActiveUpscaler();

		if (upscaler == nullptr)
			return;

		ImGui::Text("Version: %s", upscaler->GetVersion().c_str());

		const unsigned int phaseCount = settings.jitterPhases > 0 ? settings.jitterPhases
			: upscaler->GetJitterPhaseCount(renderSize, outputSize, settings.basePhaseCount);

		ImGui::Text("Jitter phases: %u", phaseCount);
		ImGui::Text("GPU memory: %.1f MB", static_cast<double>(upscaler->GetStatistics().gpuMemory) / (1024.0 * 1024.0));

		for (const GPUProfiler::Step& step : graphics.GetProfiler().GetGPUProfiler().GetSteps())
			if (std::strcmp(step.name, "UpscalePass") == 0)
				ImGui::Text("GPU time: %.2f ms (maximum %.2f ms)", step.statistics.average, step.statistics.maximum);
	}
}

void UpscalingInspector::Draw(Graphics& graphics, Scene& scene)
{
	if (!ImGui::CollapsingHeader("Upscaling"))
		return;

	ImGui::PushID("Upscaling");

	UpscalingSystem& upscaling = graphics.GetUpscaling();
	UpscalerSettings settings = upscaling.GetSettings();

	DrawUpscalerCombo(graphics, settings);
	DrawQualityCombo(graphics, settings);
	DrawRenderScale(graphics, settings);

	if (settings.type == UpscalerType::DLSS)
		DrawDlssPresets(graphics, settings.dlss);

	int exposure = static_cast<int>(settings.exposure);

	if (ImGui::Combo("exposure", &exposure, "Automatic\0Scene\0"))
		settings.exposure = static_cast<UpscalerExposure>(exposure);

	ImGui::Checkbox("mip bias", &settings.applyMipBias);

	ImGui::BeginDisabled(!settings.applyMipBias);
	ImGui::SliderFloat("mip bias offset", &settings.mipBiasOffset, -2.0f, 2.0f);
	ImGui::EndDisabled();

	DrawJitter(settings);

	ImGui::Checkbox("free memory on release", &settings.dlss.freeMemoryOnRelease);

	ImGui::Separator();

	DrawState(graphics, upscaling.GetSettings());

	if (ImGui::Button("Reset history"))
		scene.ResetTemporalHistory();

	ImGui::SameLine();

	if (ImGui::Button("Defaults"))
	{
		// which upscaler is used stays, its settings go back
		const UpscalerType type = settings.type;
		settings = UpscalerSettings{};
		settings.type = type;
	}

	if (!(settings == upscaling.GetSettings()))
		upscaling.SetSettings(settings);

	ImGui::PopID();
}
