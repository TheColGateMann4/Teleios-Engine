#pragma once
#include "Includes/CppIncludes.h"

#include "Components/CameraComponent.h"
#include "LightData.h"

class RenderTexture;

// a camera which draws into a texture in this frame
struct RenderTextureView
{
	CameraComponent camera; // as of this frame
	std::shared_ptr<RenderTexture> texture;
	LightingData lighting; // in the view space of the camera
};
