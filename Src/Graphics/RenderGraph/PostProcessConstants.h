#pragma once
#include "Scene/PostProcessSettings.h"

#include <algorithm>
#include <cmath>

// the constant buffer of PS_PostProcess.hlsl, field order has to match
struct PostProcessConstants
{
	DirectX::XMFLOAT3 colorFilter;
	float exposureScale;

	std::uint32_t toneMapping;
	float contrast;
	float saturation;
	std::uint32_t srgbOutput;

	float vignetteStrength;
	float vignetteRadius;
	float vignetteSoftness;
	std::uint32_t dither;

	float bloomIntensity; // 0 while bloom is off
	float bloomThreshold;
	float bloomKnee;
	float padding;
};

// values outside of their range are limited, so that the shader needs no checks
inline PostProcessConstants GetPostProcessConstants(const PostProcessSettings& settings)
{
	PostProcessConstants constants = {};

	constants.colorFilter = { std::max(settings.colorFilter.x, 0.0f), std::max(settings.colorFilter.y, 0.0f), std::max(settings.colorFilter.z, 0.0f) };
	constants.exposureScale = std::exp2(std::clamp(settings.exposure, -20.0f, 20.0f));

	constants.toneMapping = static_cast<std::uint32_t>(settings.toneMapping);
	constants.contrast = std::max(settings.contrast, 0.0f);
	constants.saturation = std::max(settings.saturation, 0.0f);
	constants.srgbOutput = settings.srgbOutput;

	constants.vignetteStrength = std::clamp(settings.vignetteStrength, 0.0f, 1.0f);
	constants.vignetteRadius = std::max(settings.vignetteRadius, 0.0f);
	constants.vignetteSoftness = std::max(settings.vignetteSoftness, 0.001f);

	// against banding of smooth gradients. Without curves the picture is as it always was
	constants.dither = settings.toneMapping != ToneMapping::None || settings.srgbOutput;

	if (settings.bloom.enabled)
		constants.bloomIntensity = std::clamp(settings.bloom.intensity, 0.0f, 1.0f);

	constants.bloomThreshold = std::max(settings.bloom.threshold, 0.0f);
	constants.bloomKnee = std::clamp(settings.bloom.knee, 0.0f, constants.bloomThreshold);

	return constants;
}
