#pragma once

namespace SceneLimits
{
	// passed to shaders as NUM_POINTLIGHTS
	constexpr unsigned int maxPointLights = 10;

	// has to match the default of NUM_CAMERAS in VS.hlsl. A camera takes 1 slot, a point light 6
	constexpr unsigned int maxCameraSlots = 128;

	// the transform buffer doubles when this is exceeded
	constexpr unsigned int initialTransformCapacity = 1024;
}
