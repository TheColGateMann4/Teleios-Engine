#pragma once
#include "EditorDocument.h"
#include "EditorGizmo.h"

// the mouse as the handles see it, made from the input of the window or by a test
struct GizmoInput
{
	DirectX::XMFLOAT2 point = {}; // of the window
	bool isPressed = false; // in this frame
	bool isDown = false;
	bool isCancelled = false; // Escape or the right button
	bool isSnapping = false;
	bool isFree = true; // false while the interface has the mouse: nothing is grabbed
};

// the handles of the selected entities: what they look like, which one the mouse is over, and drags. One drag is one step
class EditorGizmoTool
{
public:
	GizmoMode mode = GizmoMode::Move;
	bool isLocal = false; // the axes of the last selected entity, else those of the world. Scale always uses them
	bool isAroundEach = false; // several turn and scale around their own positions, else around their middle

	// of snapping
	float moveStep = 0.5f;
	float rotateStep = 15.0f; // degrees
	float scaleStep = 0.1f;

public:
	// true if the handles take the mouse, which picking doesn't get then
	bool Update(EditorDocument& document, const ScreenView& view, const GizmoInput& input);

	// of the selected entities as they are now, nothing without any
	std::vector<GizmoShape> GetShapes(const EditorDocument& document, const ScreenView& view) const;

	// under the mouse, or the one which is dragged
	GizmoHandle GetActive() const;
	bool IsDragging() const;

private:
	struct Target
	{
		std::uint64_t id = 0;
		GizmoStart start;
		DirectX::XMFLOAT3 position = {}; // in the world
	};

private:
	std::optional<GizmoFrame> GetFrame(const EditorDocument& document) const;
	std::vector<Target> GetTargets(const EditorDocument& document) const;
	void Drag(EditorDocument& document, const ScreenView& view, const GizmoInput& input);

private:
	std::optional<GizmoDrag> m_drag;
	std::vector<Target> m_targets;
	GizmoFrame m_frame; // of the drag
	DirectX::XMFLOAT2 m_grabbed = {}; // the point of the window
	GizmoMode m_dragMode = GizmoMode::Move;
	GizmoHandle m_active = GizmoHandle::None;
	std::uint64_t m_dragCount = 0;
	std::uint64_t m_loadCount = 0;
	bool m_hasStep = false;
};
