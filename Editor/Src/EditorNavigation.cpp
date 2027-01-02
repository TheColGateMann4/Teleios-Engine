// how the camera of the viewport is moved by the mouse, the wheel and the views along the axes
#include "EditorApplication.h"

#include "EditorViewport.h"

#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr float orbitPerPoint = 0.008f; // radians for each point of the mouse
	constexpr float speedShownFor = 1.5f; // seconds
}

EditorCameraPose EditorApplication::GetCameraPose() const
{
	const Registry& registry = scene.GetRegistry();
	const FreeCameraComponent& freeCamera = registry.Get<FreeCameraComponent>(m_viewCamera);

	return { registry.Get<TransformComponent>(m_viewCamera).GetPosition(), freeCamera.pitch, freeCamera.yaw };
}

void EditorApplication::SetCameraPose(const EditorCameraPose& pose)
{
	Registry& registry = scene.GetRegistry();

	// flying goes on from these angles
	FreeCameraComponent& freeCamera = registry.Get<FreeCameraComponent>(m_viewCamera);
	freeCamera.pitch = pose.pitch;
	freeCamera.yaw = pose.yaw;

	TransformComponent& transform = registry.Get<TransformComponent>(m_viewCamera);
	transform.SetEulerRotation({ pose.pitch, pose.yaw, 0.0f });
	transform.SetPosition(pose.position);
}

EditorSphere EditorApplication::GetLookedAt()
{
	if (const std::optional<EditorSphere> sphere = GetBoundingSphere(scene, m_document->GetSelectedEntities()))
		return *sphere;

	// what is in the middle of the window, as far away as it is
	const EditorCameraPose pose = GetCameraPose();
	const ScreenView view = GetScreenView();

	EditorSphere result;
	result.center = { 0.0f, 0.0f, 0.0f };

	if (view.projection._11 != 0.0f)
		result.center = FindSurface(m_picker, scene, view, GetMiddle(), [this](Entity entity) { return m_document->IsListed(entity); });

	const float distance = std::hypot(result.center.x - pose.position.x, result.center.y - pose.position.y, result.center.z - pose.position.z);
	const float fov = scene.GetRegistry().Get<CameraComponent>(m_viewCamera).settings.fovAngleY;

	result.radius = (std::max)(distance, 1.0f) * std::sin(fov * 0.5f);

	return result;
}

bool EditorApplication::UpdateNavigation(DirectX::XMFLOAT2 point)
{
	Input& input = window.input;

	if (m_navigation == Navigation::None)
	{
		if (m_isLooking || m_gizmo.IsDragging() || m_terrain.tool.IsStroking() || input.IsMouseCaptured() || !scene.IsAlive(m_viewCamera))
			return false;

		if (input.GetKeyDown(VK_MBUTTON))
			m_navigation = Navigation::Pan;
		else if (input.GetKeyDown(VK_LBUTTON) && input.GetKey(VK_MENU))
			m_navigation = Navigation::Orbit;
		else
			return false;

		m_pivot = GetLookedAt().center;
		m_navigationPoint = point;
	}

	if (!input.GetKey(m_navigation == Navigation::Pan ? VK_MBUTTON : VK_LBUTTON))
	{
		m_navigation = Navigation::None;
		return true;
	}

	const DirectX::XMFLOAT2 moved = { point.x - m_navigationPoint.x, point.y - m_navigationPoint.y };
	m_navigationPoint = point;

	const EditorCameraPose pose = GetCameraPose();

	if (m_navigation == Navigation::Orbit)
		SetCameraPose(EditorCamera::Orbit(pose, m_pivot, moved.x * orbitPerPoint, moved.y * orbitPerPoint));
	else
	{
		const DirectX::XMFLOAT3 forward = EditorCamera::GetForward(pose);
		const float distance = (std::max)((m_pivot.x - pose.position.x) * forward.x + (m_pivot.y - pose.position.y) * forward.y
			+ (m_pivot.z - pose.position.z) * forward.z, 1.0f);
		const float fov = scene.GetRegistry().Get<CameraComponent>(m_viewCamera).settings.fovAngleY;

		SetCameraPose(EditorCamera::Pan(pose, moved, distance, fov, static_cast<float>(graphics.GetHeight())));
	}

	return true;
}

void EditorApplication::ViewAlong(EditorAxisView view)
{
	if (!scene.IsAlive(m_viewCamera))
		return;

	const EditorSphere sphere = GetLookedAt();
	const float fov = scene.GetRegistry().Get<CameraComponent>(m_viewCamera).settings.fovAngleY;

	SetCameraPose(EditorCamera::ViewAlong(view, sphere, fov));
}

void EditorApplication::ChangeCameraSpeed(float notches)
{
	FreeCameraComponent& freeCamera = scene.GetRegistry().Get<FreeCameraComponent>(m_viewCamera);

	const float speed = EditorCamera::ChangeSpeed(freeCamera.speed, notches);

	// the fast one keeps its part of it
	freeCamera.fastSpeed *= speed / freeCamera.speed;
	freeCamera.speed = speed;

	m_speedShownFor = speedShownFor;
}

void EditorApplication::DrawCameraSpeed(float deltaTime)
{
	if (m_speedShownFor <= 0.0f || !scene.IsAlive(m_viewCamera))
		return;

	m_speedShownFor -= deltaTime;

	const std::string text = std::format("Camera speed {:.3g} m/s", scene.GetRegistry().Get<FreeCameraComponent>(m_viewCamera).speed);
	const ImVec2 size = ImGui::CalcTextSize(text.c_str());
	const ImVec2 position((static_cast<float>(graphics.GetWidth()) - size.x) * 0.5f, static_cast<float>(graphics.GetHeight()) * 0.12f);

	ImDrawList& list = *ImGui::GetForegroundDrawList();
	list.AddRectFilled(ImVec2(position.x - 8.0f, position.y - 4.0f), ImVec2(position.x + size.x + 8.0f, position.y + size.y + 4.0f),
		IM_COL32(0, 0, 0, 180), 4.0f);
	list.AddText(position, IM_COL32_WHITE, text.c_str());
}

void EditorApplication::LookAtNew()
{
	const ScreenView view = GetScreenView();
	const std::optional<EditorSphere> sphere = GetBoundingSphere(scene, m_document->GetSelectedEntities());

	if (view.projection._11 != 0.0f && sphere && !EditorCamera::IsInSight(view, *sphere))
		FocusSelection();
}
