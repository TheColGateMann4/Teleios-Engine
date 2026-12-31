#pragma once

namespace SceneLimits
{
	// capacities of the light buffers
	constexpr unsigned int maxPointLights = 64;
	constexpr unsigned int maxSpotLights = 64;

	// has to match the array in SceneLightingData of Lighting.hlsli
	constexpr unsigned int maxDirectionalLights = 2;

	// shadow maps, have to match Lighting.hlsli. Lights beyond these numbers cast no shadow
	constexpr unsigned int maxPointShadows = 4;
	constexpr unsigned int maxSpotShadows = 4;
	constexpr unsigned int cascadeCount = 4; // of the one directional light with shadows

	constexpr unsigned int cascadeResolution = 2048;
	constexpr unsigned int spotShadowResolution = 1024;
	constexpr unsigned int pointShadowResolution = 1024; // of each face

	// has to match the default of NUM_CAMERAS in VS.hlsl. A camera takes 1 slot, a shadow view 1, view models 1,
	// the unjittered active camera 1
	constexpr unsigned int maxCameraSlots = 128;

	// at the end of the camera buffer, the rest is for cameras
	constexpr unsigned int shadowCameraSlots = 6 * maxPointShadows + cascadeCount + maxSpotShadows;
	constexpr unsigned int maxCameras = maxCameraSlots - shadowCameraSlots - 2;

	// order of the shadow slots, from maxCameras on: faces of the point lights, cascades, spot lights
	constexpr unsigned int firstPointShadowSlot = maxCameras;
	constexpr unsigned int firstCascadeSlot = firstPointShadowSlot + 6 * maxPointShadows;
	constexpr unsigned int firstSpotShadowSlot = firstCascadeSlot + cascadeCount;

	// the last slot: view of the active camera with its view model projection
	constexpr unsigned int viewModelCameraSlot = maxCameraSlots - 1;

	// before it: the active camera without the jitter of upscaling, for what is drawn after the upscaler
	constexpr unsigned int unjitteredCameraSlot = maxCameraSlots - 2;

	// cameras with a render texture which are drawn in one frame, more of them take turns
	constexpr unsigned int maxRenderTextureViews = 4;

	// decals in one picture, of those in the frustum the lowest ones are dropped beyond it
	constexpr unsigned int maxDecals = 256;

	// particles of all effects together
	constexpr unsigned int maxParticles = 200000;

	// the transform buffer doubles when this is exceeded
	constexpr unsigned int initialTransformCapacity = 1024;
}
