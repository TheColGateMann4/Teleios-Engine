#pragma once
#include "Graphics/Upscaling/UpscalerSettings.h"

#include <filesystem>
#include <optional>
#include <string_view>

// arguments of the samples about upscaling, the window and runs without a user, networking has its own
struct SampleArguments
{
	std::optional<UpscalerSettings> upscaling; // only when an argument about upscaling is given
	std::optional<DirectX::XMUINT2> windowSize; // "-size <width> <height>", of the client area
	std::filesystem::path screenshot; // "-screenshot <file.png>", with the report
	bool exit = false; // "-exit", after the report
	bool vsync = true; // off with "-no-vsync"
	bool fullscreen = false; // "-fullscreen", "-size" is then the size after leaving it

	bool isUpscalerTest = false; // "-upscaler-test"
	float testDuration = 2.0f; // "-duration <seconds>" of each combination of the test
	std::filesystem::path testScreenshotFolder; // "-screenshots <folder>" of the test
};

// throws for a wrong or missing value. Arguments which it doesn't know are those of the samples
SampleArguments ParseSampleArguments(std::string_view commandLine);
