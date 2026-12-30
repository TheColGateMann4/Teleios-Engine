#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Scene/SceneLimits.h"

// the shadow views of a directional light, without anything which needs a GPU
namespace ShadowCascades
{
	// mix of the logarithmic and the uniform split
	constexpr float splitLambda = 0.6f;

	// last part of a cascade which fades to the next one, has to match Lighting.hlsli
	constexpr float fadePart = 0.1f;

	// how far casters outside of the view are still found, towards the light
	constexpr float casterDistance = 200.0f;

	struct Settings
	{
		DirectX::XMMATRIX cameraWorld = DirectX::XMMatrixIdentity(); // inverse of the view of the camera
		float fovAngleY = DirectX::XM_PIDIV2;
		float aspectRatio = 1.0f;
		float nearZ = 0.1f;
		float farZ = 400.0f;
		float shadowDistance = 120.0f; // shadows end here, or at farZ if that is closer
		DirectX::XMFLOAT3 lightDirection = { 0.0f, -1.0f, 0.0f }; // the way the light travels, in the world
		unsigned int resolution = SceneLimits::cascadeResolution;
	};

	struct Cascade
	{
		DirectX::XMMATRIX view = DirectX::XMMatrixIdentity();
		DirectX::XMMATRIX projection = DirectX::XMMatrixIdentity();
		float begin = 0.0f; // view depth range of the camera which the map covers
		float end = 0.0f;
		DirectX::XMFLOAT3 center = {}; // of the covered sphere, in the world and on whole texels
		float radius = 0.0f;
		float texelSize = 0.0f; // in the world
	};

	using Cascades = std::array<Cascade, SceneLimits::cascadeCount>;

	Cascades Calculate(const Settings& settings);
}
