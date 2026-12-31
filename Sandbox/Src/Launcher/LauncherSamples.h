#pragma once
#include <span>

// one card of the launcher
struct LauncherSample
{
	const wchar_t* title = nullptr;
	const wchar_t* description = nullptr;
	const wchar_t* argument = nullptr; // of Sandbox.exe
	int imageResource = 0; // 0 for the sample without a screenshot, which gets a drawn illustration
	unsigned int accentColor = 0; // 0xRRGGBB, of the card without an image
};

std::span<const LauncherSample> GetLauncherSamples();
