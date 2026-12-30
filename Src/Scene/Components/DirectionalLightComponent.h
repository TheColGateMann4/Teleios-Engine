#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// light from far away, such as the sun. Shines along the +Z of the entity
struct DirectionalLightComponent
{
	// saved data
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	bool castsShadows = true; // without effect until directional lights get shadow maps

	// runtime data
	unsigned int lightIndex = 0; // slot in SceneLighting, assigned every frame
};
