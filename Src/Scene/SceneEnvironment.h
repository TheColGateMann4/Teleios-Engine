#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// what surrounds the scene: ambient light, fog and sky. Plain data, colors are linear and in the world

struct FogSettings
{
	bool enabled = false;
	DirectX::XMFLOAT3 color = { 0.6f, 0.68f, 0.78f };
	float density = 0.015f; // per unit of distance, at height 0
	float startDistance = 10.0f; // from the camera
	float heightFalloff = 0.08f; // how fast the fog gets thinner with height, 0 is the same everywhere
};

enum class SkyMode
{
	Texture, // the picture of SkyboxPass
	Gradient // colors below, with discs of the first two directional lights (sun and moon) and stars
};

struct SkySettings
{
	SkyMode mode = SkyMode::Texture;

	// only for the gradient
	DirectX::XMFLOAT3 zenith = { 0.2f, 0.4f, 0.75f };
	DirectX::XMFLOAT3 horizon = { 0.6f, 0.72f, 0.88f };
	DirectX::XMFLOAT3 ground = { 0.28f, 0.26f, 0.23f };
	DirectX::XMFLOAT3 sunColor = { 1.0f, 0.95f, 0.82f }; // of the disc and the glow
	float sunDiscSize = 0.02f; // angle from the center to the edge, in radians
	float sunGlow = 0.35f;
	DirectX::XMFLOAT3 moonColor = { 0.7f, 0.74f, 0.82f };
	float moonDiscSize = 0.016f;
	float starAmount = 0.0f; // brightness of the stars, 0 to 1
};

struct SceneEnvironment
{
	// light which comes from everywhere, by the direction of the surface in the world
	DirectX::XMFLOAT3 ambientSky = { 0.02f, 0.02f, 0.02f };
	DirectX::XMFLOAT3 ambientGround = { 0.02f, 0.02f, 0.02f };

	FogSettings fog;
	SkySettings sky;
};
