#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Scene/Systems/ShadowCascades.h"

// light from far away, such as the sun. Shines along the +Z of the entity
struct DirectionalLightComponent
{
	// saved data
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	bool castsShadows = true; // only the oldest light which does so has a shadow
	float shadowDistance = 120.0f; // from the camera, clamped to its far plane

	// runtime data
	unsigned int lightIndex = 0; // slot in SceneLighting, assigned every frame
	bool hasCascades = false;
	ShadowCascades::Cascades cascades = {}; // only with hasCascades
};
