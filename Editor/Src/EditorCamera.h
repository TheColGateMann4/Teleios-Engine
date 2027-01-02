#pragma once
#include "Includes/CppIncludes.h"
#include "EditorViewport.h"

// moves of the camera of the viewport around what is looked at. Only math, angles in radians as FreeCameraComponent
// keeps them: positive pitch looks down, yaw 0 looks along +Z

struct EditorCameraPose
{
	DirectX::XMFLOAT3 position = {};
	float pitch = 0.0f;
	float yaw = 0.0f;
};

enum class EditorAxisView
{
	Front, // looks along +Z
	Back,
	Right, // from +X
	Left,
	Top,
	Bottom
};

namespace EditorCamera
{
	DirectX::XMFLOAT3 GetForward(const EditorCameraPose& pose);

	// turns around the pivot, which stays where it is on screen
	EditorCameraPose Orbit(const EditorCameraPose& pose, DirectX::XMFLOAT3 pivot, float yawDelta, float pitchDelta);

	// moves so that what is 'distance' ahead follows a mouse which moved by points of a window of that height
	EditorCameraPose Pan(const EditorCameraPose& pose, DirectX::XMFLOAT2 moved, float distance, float fovAngleY, float windowHeight);

	// looking along an axis at the middle of the sphere, far enough to see all of it
	EditorCameraPose ViewAlong(EditorAxisView view, const EditorSphere& sphere, float fovAngleY);

	// whether the middle of the sphere is ahead and well inside of the window
	bool IsInSight(const ScreenView& view, const EditorSphere& sphere);

	// a quarter faster or slower for each notch of the wheel
	float ChangeSpeed(float speed, float notches);
}
