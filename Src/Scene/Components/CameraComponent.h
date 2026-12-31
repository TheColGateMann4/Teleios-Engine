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

	// projection of view models, while this is the active camera
	float viewModelFovAngleY = _pi * 55.0f / 180.0f;
	float viewModelNearZ = 0.01f;
	float viewModelFarZ = 10.0f;
};

struct CameraComponent
{
	// saved data
	CameraSettings settings;

	// runtime data
	DirectX::XMMATRIX view = {};
	DirectX::XMMATRIX projection = {};
	DirectX::XMMATRIX jitteredProjection = {}; // what is drawn with, differs only for the active camera while upscaled
	Frustum frustum = {}; // of the projection without jitter
	unsigned int cameraIndex = 0; // slot in the camera buffer, assigned every frame
	bool viewChanged = false; // true only in the frame of the change
	bool projectionChanged = false; // of either projection
};
