#pragma once

namespace SceneLimits
{
	// capacities of the light buffers
	constexpr unsigned int maxPointLights = 64;
	constexpr unsigned int maxSpotLights = 64;

	// has to match the array in SceneLightingData of Lighting.hlsli
	constexpr unsigned int maxDirectionalLights = 2;

	// has to match the default of NUM_CAMERAS in VS.hlsl. A camera takes 1 slot, a shadow view 1
	constexpr unsigned int maxCameraSlots = 128;

	// at the end of the camera buffer, the rest is for cameras
	constexpr unsigned int shadowCameraSlots = 32;
	constexpr unsigned int maxCameras = maxCameraSlots - shadowCameraSlots;

	// the transform buffer doubles when this is exceeded
	constexpr unsigned int initialTransformCapacity = 1024;
}
