#include "EditorGizmoTool.h"

#include "EditorObjects.h"
#include "EditorWorld.h"

#include "Scene/Scene.h"

namespace
{
	// keys of merging which no field of the inspector can have
	constexpr std::uint64_t dragKeys = 0x67697A6D6F000000ull;

	DirectX::XMFLOAT3 Store(DirectX::XMVECTOR value)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, value);

		return result;
	}
}

std::vector<EditorGizmoTool::Target> EditorGizmoTool::GetTargets(const EditorDocument& document) const
{
	const Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();

	std::vector<Target> targets;

	// one below another selected one goes with that one
	for (const Entity entity : EditorObjects::GetRoots(scene, document.GetSelectedEntities()))
	{
		const TransformComponent& transform = registry.Get<TransformComponent>(entity);
		const Entity parent = registry.Get<HierarchyComponent>(entity).parent;

		Target target;
		target.id = GetEntityId(scene, entity);
		target.start.position = transform.GetPosition();
		DirectX::XMStoreFloat4(&target.start.rotation, transform.GetQuaternionRotation());
		target.start.scale = transform.GetScale();
		DirectX::XMStoreFloat4x4(&target.start.parent, EditorWorld::Get(registry, parent));
		target.position = Store(EditorWorld::Get(registry, entity).r[3]);

		targets.push_back(target);
	}

	return targets;
}

std::optional<GizmoFrame> EditorGizmoTool::GetFrame(const EditorDocument& document) const
{
	const std::vector<Target> targets = GetTargets(document);
	const std::vector<Entity> selected = document.GetSelectedEntities();

	if (targets.empty())
		return std::nullopt;

	const Registry& registry = document.GetScene().GetRegistry();
	const DirectX::XMMATRIX primary = EditorWorld::Get(registry, selected.back());

	GizmoFrame frame;

	if (isAroundEach)
		frame.pivot = Store(primary.r[3]);
	else
	{
		DirectX::XMVECTOR middle = DirectX::XMVectorZero();

		for (const Target& target : targets)
			middle = DirectX::XMVectorAdd(middle, DirectX::XMLoadFloat3(&target.position));

		frame.pivot = Store(DirectX::XMVectorScale(middle, 1.0f / static_cast<float>(targets.size())));
	}

	if (isLocal || mode == GizmoMode::Scale)
		for (size_t i = 0; i < 3; i++)
			// without a length there is no direction, the one of the world stays
			if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(primary.r[i])) > 1.0e-12f)
				frame.axes[i] = Store(DirectX::XMVector3Normalize(primary.r[i]));

	return frame;
}

std::vector<GizmoShape> EditorGizmoTool::GetShapes(const EditorDocument& document, const ScreenView& view) const
{
	const std::optional<GizmoFrame> frame = GetFrame(document);

	return frame ? EditorGizmo::GetShapes(view, m_drag ? m_dragMode : mode, *frame) : std::vector<GizmoShape>();
}

bool EditorGizmoTool::Update(EditorDocument& document, const ScreenView& view, const GizmoInput& input)
{
	// another scene was opened
	if (m_loadCount != document.GetLoadCount())
	{
		m_drag.reset();
		m_loadCount = document.GetLoadCount();
	}

	if (m_drag)
	{
		Drag(document, view, input);

		return true;
	}

	m_active = input.isFree ? EditorGizmo::Hit(GetShapes(document, view), input.point) : GizmoHandle::None;

	if (m_active == GizmoHandle::None)
		return false;

	if (input.isPressed)
	{
		const std::optional<GizmoFrame> frame = GetFrame(document);

		m_frame = *frame;
		m_targets = GetTargets(document);
		m_dragMode = mode;
		m_drag.emplace(view, mode, m_active, m_frame, input.point);
		m_grabbed = input.point;
		m_dragCount++;
		m_hasStep = false;
	}

	return true;
}

void EditorGizmoTool::Drag(EditorDocument& document, const ScreenView& view, const GizmoInput& input)
{
	if (input.isCancelled)
	{
		if (m_hasStep)
			document.DiscardStep();

		m_drag.reset();

		return;
	}

	const float step = !input.isSnapping ? 0.0f : m_dragMode == GizmoMode::Move ? moveStep : m_dragMode == GizmoMode::Rotate ? rotateStep : scaleStep;

	// a click alone changes nothing, not even by rounding
	const bool isMoved = m_hasStep || input.point.x != m_grabbed.x || input.point.y != m_grabbed.y;

	if (const std::optional<GizmoDelta> delta = m_drag->Update(view, input.point, step); delta && isMoved)
	{
		std::vector<EditorTransform> transforms;

		for (const Target& target : m_targets)
		{
			const GizmoResult result = EditorGizmo::Apply(m_dragMode, *delta, m_frame, target.start, isAroundEach ? target.position : m_frame.pivot);

			transforms.push_back({ target.id, result.position, result.rotation, result.scale });
		}

		if (document.SetTransforms(std::move(transforms), dragKeys + m_dragCount))
			m_hasStep = true;
	}

	if (!input.isDown)
		m_drag.reset();
}

GizmoHandle EditorGizmoTool::GetActive() const
{
	return m_active;
}

bool EditorGizmoTool::IsDragging() const
{
	return m_drag.has_value();
}
