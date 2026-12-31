#pragma once
#include "UpscalerTypes.h"
#include "DlssSettings.h"

struct UpscalerSettings
{
	UpscalerType type = UpscalerType::None;
	UpscalerQuality quality = UpscalerQuality::Auto;
	float renderScale = 0.0f; // render width / output width, 0 takes the optimal size of the quality
	UpscalerExposure exposure = UpscalerExposure::Automatic;

	float mipBiasOffset = 0.0f; // added to the automatic bias
	bool applyMipBias = true;

	unsigned int jitterPhases = 0; // 0 is automatic
	unsigned int basePhaseCount = 8; // of the automatic count, at the output size

	DlssSettings dlss;

	bool operator==(const UpscalerSettings&) const = default;
};

// whether the upscaler has to be configured again. Mip bias and jitter are applied every frame
inline bool NeedsConfiguration(const UpscalerSettings& applied, UpscalerSettings settings)
{
	settings.mipBiasOffset = applied.mipBiasOffset;
	settings.applyMipBias = applied.applyMipBias;
	settings.jitterPhases = applied.jitterPhases;
	settings.basePhaseCount = applied.basePhaseCount;

	return !(settings == applied);
}
