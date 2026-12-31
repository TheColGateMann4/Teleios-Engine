#pragma once
#include "UpscalerTypes.h"

#include <array>

// the model of DLSS. Kept apart from the SDK, so that settings don't depend on it
enum class DlssPreset
{
	Default, // chosen by the SDK for the quality
	E, // convolutional model, deprecated, about a third of the cost of K
	F, // convolutional model, deprecated
	J, // first transformer model
	K, // transformer model, default of NativeAA, Quality and Balanced
	L, // newer and slower before RTX 40, default of UltraPerformance, always measures the exposure itself
	M, // newer and slower before RTX 40, default of Performance, always measures the exposure itself
	Count
};

inline const char* GetName(DlssPreset preset)
{
	switch (preset)
	{
		case DlssPreset::Default: return "Default";
		case DlssPreset::E: return "E";
		case DlssPreset::F: return "F";
		case DlssPreset::J: return "J";
		case DlssPreset::K: return "K";
		case DlssPreset::L: return "L";
		case DlssPreset::M: return "M";
		case DlssPreset::Count:
		default: return "Unknown";
	}
}

struct DlssSettings
{
	// one for each quality without Auto
	std::array<DlssPreset, static_cast<size_t>(UpscalerQuality::Count) - 1> presets = {};
	bool freeMemoryOnRelease = true;

	// quality can't be Auto
	static constexpr size_t GetPresetIndex(UpscalerQuality quality)
	{
		return static_cast<size_t>(quality) - 1;
	}

	bool operator==(const DlssSettings&) const = default;
};
