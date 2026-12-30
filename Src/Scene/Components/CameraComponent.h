#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"

struct CameraSettings
{
	float fovAngleY = _pi / 2;
	float aspectRatio = 1.0f;
	float nearZ = 0.1f;
	float farZ = 400.0f;
	bool matchViewportAspect = true;
};

struct CameraComponent
{
	// saved data
	CameraSettings settings;

	// runtime data
	DirectX::XMMATRIX view = {};
	DirectX::XMMATRIX projection = {};
	Frustum frustum = {};
	unsigned int cameraIndex = 0; // slot in the camera buffer, assigned every frame
	bool viewChanged = false; // true only in the frame of the change
	bool projectionChanged = false;
};
