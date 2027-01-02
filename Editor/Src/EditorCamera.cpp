#include "EditorCamera.h"

#include "Scene/ScenePicking.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace
{
	constexpr float steepest = 0.999f * XM_PIDIV2; // as the free camera of the engine
	constexpr float slowest = 0.25f;
	constexpr float fastest = 500.0f;

	XMVECTOR GetRotation(float pitch, float yaw)
	{
		return XMQuaternionRotationRollPitchYaw(pitch, yaw, 0.0f);
	}
}

XMFLOAT3 EditorCamera::GetForward(const EditorCameraPose& pose)
{
	XMFLOAT3 forward;
	XMStoreFloat3(&forward, XMVector3Rotate(g_XMIdentityR2, GetRotation(pose.pitch, pose.yaw)));

	return forward;
}

EditorCameraPose EditorCamera::Orbit(const EditorCameraPose& pose, XMFLOAT3 pivot, float yawDelta, float pitchDelta)
{
	EditorCameraPose result;
	result.yaw = std::remainder(pose.yaw + yawDelta, XM_2PI);
	result.pitch = std::clamp(pose.pitch + pitchDelta, -steepest, steepest);

	// where the camera is seen from the pivot, in its own directions, which it keeps
	const XMVECTOR center = XMLoadFloat3(&pivot);
	const XMVECTOR local = XMVector3InverseRotate(XMVectorSubtract(XMLoadFloat3(&pose.position), center), GetRotation(pose.pitch, pose.yaw));

	XMStoreFloat3(&result.position, XMVectorAdd(center, XMVector3Rotate(local, GetRotation(result.pitch, result.yaw))));

	return result;
}

EditorCameraPose EditorCamera::Pan(const EditorCameraPose& pose, XMFLOAT2 moved, float distance, float fovAngleY, float windowHeight)
{
	const float perPoint = 2.0f * distance * std::tan(fovAngleY * 0.5f) / (std::max)(windowHeight, 1.0f);
	const XMVECTOR offset = XMVector3Rotate(XMVectorSet(-moved.x * perPoint, moved.y * perPoint, 0.0f, 0.0f), GetRotation(pose.pitch, pose.yaw));

	EditorCameraPose result = pose;
	XMStoreFloat3(&result.position, XMVectorAdd(XMLoadFloat3(&pose.position), offset));

	return result;
}

EditorCameraPose EditorCamera::ViewAlong(EditorAxisView view, const EditorSphere& sphere, float fovAngleY)
{
	EditorCameraPose result;

	switch (view)
	{
		case EditorAxisView::Front: break;
		case EditorAxisView::Back: result.yaw = XM_PI; break;
		case EditorAxisView::Right: result.yaw = -XM_PIDIV2; break;
		case EditorAxisView::Left: result.yaw = XM_PIDIV2; break;
		case EditorAxisView::Top: result.pitch = steepest; break;
		case EditorAxisView::Bottom: result.pitch = -steepest; break;
	}

	result.position = GetViewPosition(sphere, GetForward(result), fovAngleY);

	return result;
}

bool EditorCamera::IsInSight(const ScreenView& view, const EditorSphere& sphere)
{
	const std::optional<XMFLOAT3> point = ScenePicking::ToScreen(view, sphere.center);

	constexpr float edge = 0.05f; // of the window, what is at the very border is hardly seen

	return point && point->x >= view.size.x * edge && point->x <= view.size.x * (1.0f - edge)
		&& point->y >= view.size.y * edge && point->y <= view.size.y * (1.0f - edge);
}

float EditorCamera::ChangeSpeed(float speed, float notches)
{
	return std::clamp(speed * std::pow(1.25f, notches), slowest, fastest);
}
