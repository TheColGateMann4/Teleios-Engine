#pragma once
#include "Scene/PostProcessSettings.h"

#include <algorithm>

// the values of the settings as PS_AmbientOcclusion.hlsl gets them
struct AmbientOcclusionConstants
{
	bool active; // nothing is drawn otherwise
	float radius;
	float intensity;
	float power;
	float fadeDistance;
};

inline AmbientOcclusionConstants GetAmbientOcclusionConstants(const AmbientOcclusionSettings& settings)
{
	AmbientOcclusionConstants constants = {};

	constants.radius = std::max(settings.radius, 0.0f);
	constants.intensity = std::max(settings.intensity, 0.0f);
	constants.power = std::max(settings.power, 0.01f);
	constants.fadeDistance = std::max(settings.fadeDistance, 0.01f);
	constants.active = settings.enabled && constants.radius > 0.0f && constants.intensity > 0.0f;

	return constants;
}
