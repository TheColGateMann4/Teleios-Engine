#pragma once
#include "Includes/CppIncludes.h"

class RenderTexture;

// makes the camera of the entity draw into a texture, the camera needs not be the active one
struct CameraRenderTargetComponent
{
	// saved data
	std::shared_ptr<RenderTexture> texture;
	bool enabled = true;
	unsigned int updateInterval = 1; // in frames, 1 is every frame

	// runtime data
	std::optional<std::uint64_t> lastUpdate; // frame of the scene
	size_t lastPlace = 0; // among the views of that frame
};
