#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"

struct PointLightComponent
{
	// saved data
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	float attenuationQuadratic = 0.2f;
	float attenuationLinear = 0.04f;
	float attenuationConstant = 0.07f;
	float range = 400.0f; // the light fades out to nothing at this distance
	bool castsShadows = true; // only maxPointShadows of these lights have a shadow at once
	int shadowPriority = 0; // higher ones get a shadow first, then the closest

	// runtime data
	unsigned int lightIndex = 0; // slot in the light buffer, assigned every frame
	std::array<DirectX::XMMATRIX, 6> shadowViews = {};
	std::array<Frustum, 6> shadowFrustums = {};
	DirectX::XMMATRIX shadowProjection = {};
	int shadowSlot = -1; // cube of the shadow map array, -1 without a shadow
	unsigned int shadowCameraIndex = 0; // first of 6 slots in the camera buffer
	bool shadowChanged = false; // true only in the frame of the change
};
