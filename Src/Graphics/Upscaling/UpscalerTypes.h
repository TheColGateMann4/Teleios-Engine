#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include <cstddef>

enum class UpscalerType
{
	None,
	DLSS,
	Count
};

enum class UpscalerQuality
{
	Auto, // depends on the height of the output
	NativeAA, // no scaling, only antialiasing
	Quality,
	Balanced,
	Performance,
	UltraPerformance,
	Count
};

// render sizes an upscaler takes. Equal minimum and maximum are a fixed size
struct UpscalerResolution
{
	DirectX::XMUINT2 optimal;
	DirectX::XMUINT2 minimum;
	DirectX::XMUINT2 maximum;
};

enum class UpscalerSupport
{
	Supported,
	WrongAdapter,
	OutdatedDriver,
	OutdatedSystem,
	MissingRuntime,
	Failed
};

enum class UpscalerExposure
{
	Automatic, // the upscaler measures it
	Scene // it gets the exposure of PostProcessSettings
};

// for the inspector and the command line
inline const char* GetName(UpscalerType type)
{
	switch (type)
	{
		case UpscalerType::None: return "None";
		case UpscalerType::DLSS: return "DLSS";
		case UpscalerType::Count:
		default: return "Unknown";
	}
}

inline const char* GetName(UpscalerQuality quality)
{
	switch (quality)
	{
		case UpscalerQuality::Auto: return "Auto";
		case UpscalerQuality::NativeAA: return "NativeAA";
		case UpscalerQuality::Quality: return "Quality";
		case UpscalerQuality::Balanced: return "Balanced";
		case UpscalerQuality::Performance: return "Performance";
		case UpscalerQuality::UltraPerformance: return "UltraPerformance";
		case UpscalerQuality::Count:
		default: return "Unknown";
	}
}

inline const char* GetName(UpscalerSupport support)
{
	switch (support)
	{
		case UpscalerSupport::Supported: return "Supported";
		case UpscalerSupport::WrongAdapter: return "WrongAdapter";
		case UpscalerSupport::OutdatedDriver: return "OutdatedDriver";
		case UpscalerSupport::OutdatedSystem: return "OutdatedSystem";
		case UpscalerSupport::MissingRuntime: return "MissingRuntime";
		case UpscalerSupport::Failed: return "Failed";
		default: return "Unknown";
	}
}

inline const char* GetName(UpscalerExposure exposure)
{
	switch (exposure)
	{
		case UpscalerExposure::Automatic: return "Automatic";
		case UpscalerExposure::Scene: return "Scene";
		default: return "Unknown";
	}
}
