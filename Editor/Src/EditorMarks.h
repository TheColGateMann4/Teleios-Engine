#pragma once
#include "EditorGizmo.h"
#include "Ecs/Entity.h"
#include "Ecs/Registry.h"
#include "Scene/DebugDraw.h"

struct ImDrawList;
class Scene;

// how the viewport shows what has no mesh, and the handles
namespace EditorMarks
{
	enum class Icon
	{
		Empty,
		Camera,
		PointLight,
		SpotLight,
		Sun,
		Sound,
		Reverb,
		Decal,
		Trigger,
		Body,
		Particles,
		Water
	};

	// of an entity without a mesh
	Icon GetIcon(const Registry& registry, Entity entity);

	void DrawIcon(ImDrawList& list, DirectX::XMFLOAT2 center, Icon icon, unsigned int color);

	// what an entity reaches: the range of a light or sound, the view of a camera, the box of a decal or volume, the
	// shape of a body
	void DrawShape(Scene& scene, Entity entity, DebugColor color);

	void DrawGizmo(ImDrawList& list, std::span<const GizmoShape> shapes, GizmoHandle active);
}
