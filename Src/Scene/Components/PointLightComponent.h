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
	bool castsShadows = true; // only the oldest light which does so has a shadow for now

	// runtime data
	unsigned int lightIndex = 0; // slot in the light buffer, assigned every frame
	std::array<DirectX::XMMATRIX, 6> shadowViews = {};
	std::array<Frustum, 6> shadowFrustums = {};
	DirectX::XMMATRIX shadowProjection = {};
	unsigned int shadowCameraIndex = 0; // first of 6 slots in the camera buffer
	bool shadowChanged = false; // true only in the frame of the change
};
