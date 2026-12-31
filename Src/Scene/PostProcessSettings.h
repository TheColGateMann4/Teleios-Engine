#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// how the finished picture of the active camera gets to the screen. Plain data, the defaults change nothing.
// Render textures of cameras are not affected, they are processed with the picture which shows them

enum class ToneMapping
{
	None, // values above 1 are cut off
	Aces, // fit of the ACES film curve
	Reinhard,
	Neutral // colours stay as they are, only highlights are compressed (after Khronos PBR Neutral)
};

struct BloomSettings
{
	bool enabled = false;
	float threshold = 1.0f; // of the exposed colour, only what is brighter glows
	float knee = 0.5f; // how far below the threshold the glow fades in
	float intensity = 0.1f; // part of the bright light which is spread around, 0 to 1
	float scatter = 0.7f; // how wide the glow is, 0 to 1
};

// darkens the ambient light, not the lights, in creases and where things touch
struct AmbientOcclusionSettings
{
	bool enabled = false;
	float radius = 0.5f; // in metres, how far around a point it looks for what covers it
	float intensity = 1.0f;
	float power = 1.0f; // above 1 the darkening is stronger in creases than on open surfaces
	float fadeDistance = 100.0f; // from the camera, further away there is none
};

struct PostProcessSettings
{
	float exposure = 0.0f; // in stops, 1 doubles the brightness
	ToneMapping toneMapping = ToneMapping::None;

	// applied before tone mapping
	DirectX::XMFLOAT3 colorFilter = { 1.0f, 1.0f, 1.0f };
	float contrast = 1.0f; // around middle grey
	float saturation = 1.0f;

	float vignetteStrength = 0.0f; // darkening of the corners, 0 to 1
	float vignetteRadius = 0.4f; // where it begins, 0 is the middle of the screen and 1 a corner
	float vignetteSoftness = 0.6f;

	// encodes the result to sRGB. Off by default: the samples are lit for values which are shown as they are
	bool srgbOutput = false;

	BloomSettings bloom;
	AmbientOcclusionSettings ambientOcclusion;
};
