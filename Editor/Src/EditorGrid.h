#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

class DebugDraw;

// the grid on the ground of the viewport. It is lines of DebugDraw, so it is drawn for this frame only and never saved
namespace EditorGrid
{
	constexpr int cellsAround = 50; // to each side of the camera
	constexpr int majorEvery = 10;

	// a metre, and ten times as much each time the camera is much higher
	float GetCellSize(float cameraHeight);

	// around the camera, fading with the distance. The line along X through the origin is red, the one along Z blue.
	// The lines are lifted towards the camera by a part of their distance, so that a floor at height 0 doesn't flicker
	// through them, also where it is seen flatly
	void Draw(DebugDraw& debugDraw, DirectX::XMFLOAT3 camera);
}
