#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// shines along the +Z of the entity
struct SpotLightComponent
{
	// saved data
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	float attenuationQuadratic = 0.2f;
	float attenuationLinear = 0.04f;
	float attenuationConstant = 0.07f;
	float range = 50.0f;
	float innerAngle = DirectX::XM_PI / 8.0f; // half angles of the cone, in radians
	float outerAngle = DirectX::XM_PI / 6.0f;
	bool castsShadows = true; // only maxSpotShadows of these lights have a shadow at once
	int shadowPriority = 0; // higher ones get a shadow first, then the closest

	// runtime data
	unsigned int lightIndex = 0; // slot in the light buffer, assigned every frame
	int shadowSlot = -1; // slice of the shadow map array, -1 without a shadow
	DirectX::XMMATRIX shadowView = {}; // only with a slot
	DirectX::XMMATRIX shadowProjection = {};
};
