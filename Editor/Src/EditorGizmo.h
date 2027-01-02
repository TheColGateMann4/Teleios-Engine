#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Scene/ScenePicking.h"

#include <array>
#include <span>

// the math of the handles which move, turn and scale in the viewport. It draws nothing and knows no scene: the shapes
// are points of the window, which are also what the mouse is tested against

enum class GizmoMode
{
	Move,
	Rotate,
	Scale
};

enum class GizmoHandle
{
	None,
	X,
	Y,
	Z,
	YZ, // the planes, named after the two axes they hold
	ZX,
	XY,
	Middle // along the screen, uniform for scale, around the view direction for rotation
};

// where the handles are: at a point of the world, along three axes of length 1
struct GizmoFrame
{
	DirectX::XMFLOAT3 pivot = {};
	std::array<DirectX::XMFLOAT3, 3> axes = { DirectX::XMFLOAT3{ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
};

// one line or area of a handle
struct GizmoShape
{
	GizmoHandle handle = GizmoHandle::None;
	std::vector<DirectX::XMFLOAT2> points;
	bool isFilled = false; // hit anywhere inside, else along the line
};

// what a drag has done since it began
struct GizmoDelta
{
	DirectX::XMFLOAT3 translation = {}; // in the world
	DirectX::XMFLOAT3 axis = { 0.0f, 1.0f, 0.0f }; // of the rotation, in the world
	float angle = 0.0f; // radians
	DirectX::XMFLOAT3 factors = { 1.0f, 1.0f, 1.0f }; // of scale, along the axes of the frame
};

// an entity as it was when a drag began
struct GizmoStart
{
	DirectX::XMFLOAT3 position = {}; // relative to the parent, like the rest
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4X4 parent = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }; // its world transform
};

// what of it changes
struct GizmoResult
{
	std::optional<DirectX::XMFLOAT3> position;
	std::optional<DirectX::XMFLOAT4> rotation;
	std::optional<DirectX::XMFLOAT3> scale;
};

namespace EditorGizmo
{
	constexpr float pixels = 90.0f; // length of an axis on the screen, whatever the distance is

	// the length of an axis in the world, 0 behind the camera
	float GetSize(const ScreenView& view, DirectX::XMFLOAT3 pivot);

	// what is drawn. Handles which are seen edge on are left out, nothing behind the camera
	std::vector<GizmoShape> GetShapes(const ScreenView& view, GizmoMode mode, const GizmoFrame& frame);

	GizmoHandle Hit(std::span<const GizmoShape> shapes, DirectX::XMFLOAT2 point);

	// what a drag does with an entity. It turns and scales around 'pivot', which is where it is for itself
	GizmoResult Apply(GizmoMode mode, const GizmoDelta& delta, const GizmoFrame& frame, const GizmoStart& start, DirectX::XMFLOAT3 pivot);
}

// one drag of a handle, from the point where it was grabbed
class GizmoDrag
{
public:
	GizmoDrag(const ScreenView& view, GizmoMode mode, GizmoHandle handle, const GizmoFrame& frame, DirectX::XMFLOAT2 point);

public:
	// nothing while the point says nothing, such as for an axis which points at the camera. With a step the result is a
	// multiple of it: a distance, degrees or a factor
	std::optional<GizmoDelta> Update(const ScreenView& view, DirectX::XMFLOAT2 point, float step = 0.0f) const;

private:
	// along the axis, or from the pivot in the plane. Nothing if the ray misses or runs along it
	std::optional<float> GetAlongAxis(const ScreenView& view, DirectX::XMFLOAT2 point) const;
	std::optional<DirectX::XMFLOAT3> GetOnPlane(const ScreenView& view, DirectX::XMFLOAT2 point) const;

private:
	GizmoMode m_mode;
	GizmoHandle m_handle;
	GizmoFrame m_frame;
	DirectX::XMFLOAT2 m_point;
	DirectX::XMFLOAT3 m_normal = { 0.0f, 1.0f, 0.0f }; // of the plane which is dragged in, or the axis of rotation
	float m_size = 0.0f;
	std::optional<float> m_startAlong;
	std::optional<DirectX::XMFLOAT3> m_startOnPlane;
	std::optional<DirectX::XMFLOAT2> m_tangent; // of a ring which is seen edge on, in the window
};
