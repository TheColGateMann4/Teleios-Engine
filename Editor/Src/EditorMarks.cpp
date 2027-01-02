#include "EditorMarks.h"

#include "EditorWorld.h"

#include "Physics/PhysicsShape.h"
#include "Scene/Scene.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/WaterComponent.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace
{
	using namespace DirectX;

	constexpr size_t maxTriangles = 2000; // of a collider which is outlined

	struct Pose
	{
		XMMATRIX matrix; // rotation and position, without scale
		XMFLOAT3 position = {};
		XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	};

	XMFLOAT3 Store(XMVECTOR value)
	{
		XMFLOAT3 result;
		XMStoreFloat3(&result, value);

		return result;
	}

	Pose GetPose(const Registry& registry, Entity entity)
	{
		const XMMATRIX world = EditorWorld::Get(registry, entity);

		Pose pose;
		XMVECTOR scale, rotation, position;

		if (XMMatrixDecompose(&scale, &rotation, &position, world))
		{
			XMStoreFloat3(&pose.scale, scale);
			XMStoreFloat4(&pose.rotation, rotation);
		}

		pose.position = Store(world.r[3]);
		pose.matrix = XMMatrixMultiply(XMMatrixRotationQuaternion(XMLoadFloat4(&pose.rotation)), XMMatrixTranslationFromVector(world.r[3]));

		return pose;
	}

	XMFLOAT3 Transform(const XMMATRIX& matrix, float x, float y, float z)
	{
		return Store(XMVector3TransformCoord(XMVectorSet(x, y, z, 1.0f), matrix));
	}

	void DrawCollider(DebugDraw& draw, const PhysicsShape& shape, const XMMATRIX& matrix, const DebugStyle& style)
	{
		XMVECTOR scale, quaternion, position;

		if (!XMMatrixDecompose(&scale, &quaternion, &position, matrix))
			return;

		XMFLOAT4 rotation;
		XMStoreFloat4(&rotation, quaternion);

		switch (shape.GetType())
		{
			case PhysicsShapeType::Box:
				draw.Box(Store(position), static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents(), rotation, style);
				break;

			case PhysicsShapeType::Sphere:
				draw.Sphere(Store(position), static_cast<const PhysicsSphereShape&>(shape).GetRadius(), style);
				break;

			case PhysicsShapeType::Capsule:
			{
				const auto& capsule = static_cast<const PhysicsCapsuleShape&>(shape);
				const float half = (std::max)(capsule.GetHeight() * 0.5f - capsule.GetRadius(), 0.0f);

				draw.Capsule(Transform(matrix, 0.0f, -half, 0.0f), Transform(matrix, 0.0f, half, 0.0f), capsule.GetRadius(), style);
				break;
			}

			case PhysicsShapeType::Pyramid:
			{
				const XMFLOAT3 half = static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents();
				const XMFLOAT3 tip = Transform(matrix, 0.0f, half.y, 0.0f);
				const XMFLOAT3 corners[] = { Transform(matrix, -half.x, -half.y, -half.z), Transform(matrix, half.x, -half.y, -half.z),
					Transform(matrix, half.x, -half.y, half.z), Transform(matrix, -half.x, -half.y, half.z) };

				for (size_t i = 0; i < 4; i++)
				{
					draw.Line(corners[i], corners[(i + 1) % 4], style);
					draw.Line(corners[i], tip, style);
				}
				break;
			}

			case PhysicsShapeType::Mesh:
			{
				const auto& mesh = static_cast<const PhysicsMeshShape&>(shape);
				const auto& vertices = mesh.GetVertices();
				const auto& indices = mesh.GetIndices();

				for (size_t i = 0; i + 2 < (std::min)(indices.size(), maxTriangles * 3); i += 3)
					for (size_t j = 0; j < 3; j++)
					{
						const XMFLOAT3 a = vertices[indices[i + j]];
						const XMFLOAT3 b = vertices[indices[i + (j + 1) % 3]];

						draw.Line(Transform(matrix, a.x, a.y, a.z), Transform(matrix, b.x, b.y, b.z), style);
					}
				break;
			}

			case PhysicsShapeType::Convex:
			{
				// the box around its points, its faces are not kept
				BoundingBox box;

				for (const XMFLOAT3& point : static_cast<const PhysicsConvexShape&>(shape).GetPoints())
					box.Add(BoundingBox(point, point));

				if (box.min.x <= box.max.x)
				{
					const XMFLOAT3 half = { (box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f, (box.max.z - box.min.z) * 0.5f };

					draw.Box(Transform(matrix, box.min.x + half.x, box.min.y + half.y, box.min.z + half.z), half, rotation, style);
				}
				break;
			}

			case PhysicsShapeType::Compound:
				for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(shape).GetParts())
					DrawCollider(draw, *part.shape, XMMatrixMultiply(XMMatrixMultiply(XMMatrixRotationQuaternion(XMLoadFloat4(&part.rotation)),
						XMMatrixTranslation(part.position.x, part.position.y, part.position.z)), matrix), style);
				break;

			default:
				break;
		}
	}
}

EditorMarks::Icon EditorMarks::GetIcon(const Registry& registry, Entity entity)
{
	if (registry.Has<CameraComponent>(entity))
		return Icon::Camera;

	if (registry.Has<PointLightComponent>(entity))
		return Icon::PointLight;

	if (registry.Has<SpotLightComponent>(entity))
		return Icon::SpotLight;

	if (registry.Has<DirectionalLightComponent>(entity))
		return Icon::Sun;

	if (registry.Has<AudioSourceComponent>(entity))
		return Icon::Sound;

	if (registry.Has<AudioReverbVolumeComponent>(entity))
		return Icon::Reverb;

	if (registry.Has<DecalComponent>(entity))
		return Icon::Decal;

	if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
		return physics->description.isTrigger ? Icon::Trigger : Icon::Body;

	if (registry.Has<ParticleEffectComponent>(entity))
		return Icon::Particles;

	if (registry.Has<WaterComponent>(entity))
		return Icon::Water;

	return Icon::Empty;
}

void EditorMarks::DrawIcon(ImDrawList& list, XMFLOAT2 center, Icon icon, unsigned int color)
{
	const float x = center.x;
	const float y = center.y;

	list.AddCircleFilled(ImVec2(x, y), 11.0f, IM_COL32(20, 20, 24, 170));

	const auto line = [&](float x0, float y0, float x1, float y1) { list.AddLine(ImVec2(x + x0, y + y0), ImVec2(x + x1, y + y1), color, 1.6f); };

	const auto rays = [&](float from, float to)
		{
			for (int i = 0; i < 8; i++)
			{
				const float angle = XM_2PI * static_cast<float>(i) / 8.0f;

				line(from * std::cos(angle), from * std::sin(angle), to * std::cos(angle), to * std::sin(angle));
			}
		};

	switch (icon)
	{
		case Icon::Camera:
			list.AddRect(ImVec2(x - 7.0f, y - 4.0f), ImVec2(x + 3.0f, y + 5.0f), color, 0.0f, 0, 1.6f);
			list.AddTriangleFilled(ImVec2(x + 3.0f, y + 0.5f), ImVec2(x + 8.0f, y - 4.0f), ImVec2(x + 8.0f, y + 5.0f), color);
			break;

		case Icon::PointLight:
			list.AddCircleFilled(ImVec2(x, y), 4.0f, color);
			rays(6.0f, 9.0f);
			break;

		case Icon::SpotLight:
			list.AddCircleFilled(ImVec2(x, y - 5.0f), 3.0f, color);
			line(-2.0f, -3.0f, -7.0f, 7.0f);
			line(2.0f, -3.0f, 7.0f, 7.0f);
			line(-7.0f, 7.0f, 7.0f, 7.0f);
			break;

		case Icon::Sun:
			list.AddCircle(ImVec2(x, y), 5.0f, color, 0, 1.6f);
			rays(7.0f, 10.0f);
			break;

		case Icon::Sound:
			list.AddRectFilled(ImVec2(x - 8.0f, y - 3.0f), ImVec2(x - 4.0f, y + 3.0f), color);
			list.AddTriangleFilled(ImVec2(x - 5.0f, y), ImVec2(x + 1.0f, y - 7.0f), ImVec2(x + 1.0f, y + 7.0f), color);
			line(4.0f, -4.0f, 6.0f, 0.0f);
			line(6.0f, 0.0f, 4.0f, 4.0f);
			break;

		case Icon::Reverb:
			for (const float radius : { 3.0f, 6.0f, 9.0f })
				list.AddCircle(ImVec2(x, y), radius, color, 0, 1.2f);
			break;

		case Icon::Decal:
			list.AddRect(ImVec2(x - 7.0f, y - 7.0f), ImVec2(x + 7.0f, y + 7.0f), color, 0.0f, 0, 1.6f);
			list.AddCircleFilled(ImVec2(x, y), 3.0f, color);
			break;

		case Icon::Trigger:
		case Icon::Body:
			for (float corner = -7.0f; corner <= 7.0f; corner += 14.0f)
			{
				line(corner, -7.0f, corner, -2.0f);
				line(corner, 2.0f, corner, 7.0f);
				line(-7.0f, corner, -2.0f, corner);
				line(2.0f, corner, 7.0f, corner);
			}

			if (icon == Icon::Trigger)
				list.AddTriangleFilled(ImVec2(x - 2.0f, y - 4.0f), ImVec2(x + 4.0f, y), ImVec2(x - 2.0f, y + 4.0f), color);
			else
				list.AddRectFilled(ImVec2(x - 3.0f, y - 3.0f), ImVec2(x + 3.0f, y + 3.0f), color);
			break;

		case Icon::Particles:
			for (const ImVec2 dot : { ImVec2(0.0f, -6.0f), ImVec2(-5.0f, -1.0f), ImVec2(4.0f, -2.0f), ImVec2(0.0f, 2.0f), ImVec2(-3.0f, 6.0f), ImVec2(5.0f, 5.0f) })
				list.AddCircleFilled(ImVec2(x + dot.x, y + dot.y), 1.8f, color);
			break;

		case Icon::Water:
			for (float row = -4.0f; row <= 4.0f; row += 4.0f)
			{
				line(-8.0f, row, -4.0f, row - 3.0f);
				line(-4.0f, row - 3.0f, 0.0f, row);
				line(0.0f, row, 4.0f, row - 3.0f);
				line(4.0f, row - 3.0f, 8.0f, row);
			}
			break;

		default:
			line(-7.0f, 0.0f, 7.0f, 0.0f);
			line(0.0f, -7.0f, 0.0f, 7.0f);
			list.AddCircle(ImVec2(x, y), 4.0f, color, 0, 1.2f);
			break;
	}
}

void EditorMarks::DrawShape(Scene& scene, Entity entity, DebugColor color)
{
	const Registry& registry = scene.GetRegistry();
	DebugDraw& draw = scene.GetDebugDraw();

	const DebugStyle style = { color, 0.0f, DebugDepth::AlwaysVisible };
	const DebugStyle faint = { { color.r, color.g, color.b, color.a * 0.4f }, 0.0f, DebugDepth::AlwaysVisible };
	const Pose pose = GetPose(registry, entity);

	const XMFLOAT3 forward = Store(XMVector3Normalize(pose.matrix.r[2]));

	if (const PointLightComponent* light = registry.TryGet<PointLightComponent>(entity))
		draw.Sphere(pose.position, light->range, faint);

	if (const SpotLightComponent* light = registry.TryGet<SpotLightComponent>(entity))
	{
		const float reach = light->range * std::cos(light->outerAngle);
		const XMFLOAT3 base = { pose.position.x + forward.x * reach, pose.position.y + forward.y * reach, pose.position.z + forward.z * reach };

		draw.Cone(pose.position, base, light->range * std::sin(light->outerAngle), style);
	}

	if (registry.Has<DirectionalLightComponent>(entity))
		draw.Ray(pose.position, forward, 2.0f, style);

	if (const CameraComponent* camera = registry.TryGet<CameraComponent>(entity))
	{
		const CameraSettings& settings = camera->settings;

		// only its beginning, the far plane would be out of sight
		const float nearZ = (std::max)(settings.nearZ, 0.01f);
		const float farZ = (std::max)(nearZ + 0.1f, (std::min)(settings.farZ, 3.0f));

		draw.Frustum(XMMatrixMultiply(XMMatrixInverse(nullptr, pose.matrix),
			XMMatrixPerspectiveFovLH(settings.fovAngleY, (std::max)(settings.aspectRatio, 0.1f), nearZ, farZ)), style);
	}

	if (registry.Has<DecalComponent>(entity))
	{
		draw.Box(pose.position, { pose.scale.x * 0.5f, pose.scale.y * 0.5f, pose.scale.z * 0.5f }, pose.rotation, style);
		draw.Ray(pose.position, forward, pose.scale.z, style);
	}

	if (const AudioSourceComponent* sound = registry.TryGet<AudioSourceComponent>(entity); sound != nullptr && sound->description.isSpatial)
	{
		draw.Sphere(pose.position, sound->description.minDistance, style);
		draw.Sphere(pose.position, sound->description.maxDistance, faint);
	}

	if (const AudioReverbVolumeComponent* reverb = registry.TryGet<AudioReverbVolumeComponent>(entity))
	{
		const XMFLOAT3 half = reverb->description.halfExtents;
		const float fade = reverb->description.fadeDistance;

		draw.Box(pose.position, half, pose.rotation, style);
		draw.Box(pose.position, { half.x + fade, half.y + fade, half.z + fade }, pose.rotation, faint);
	}

	if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity); physics != nullptr && physics->description.shape)
		DrawCollider(draw, *physics->description.shape, pose.matrix, style);
}

void EditorMarks::DrawGizmo(ImDrawList& list, std::span<const GizmoShape> shapes, GizmoHandle active)
{
	for (const GizmoShape& shape : shapes)
	{
		ImU32 color = IM_COL32(230, 230, 230, 255);

		if (shape.handle == GizmoHandle::X || shape.handle == GizmoHandle::YZ)
			color = IM_COL32(235, 70, 70, 255);
		else if (shape.handle == GizmoHandle::Y || shape.handle == GizmoHandle::ZX)
			color = IM_COL32(90, 210, 70, 255);
		else if (shape.handle == GizmoHandle::Z || shape.handle == GizmoHandle::XY)
			color = IM_COL32(70, 130, 245, 255);

		const bool isActive = shape.handle == active;

		if (isActive)
			color = IM_COL32(255, 225, 40, 255);

		static_assert(sizeof(ImVec2) == sizeof(XMFLOAT2));
		const ImVec2* points = reinterpret_cast<const ImVec2*>(shape.points.data());
		const int count = static_cast<int>(shape.points.size());

		if (shape.isFilled)
		{
			list.AddConvexPolyFilled(points, count, (color & ~IM_COL32_A_MASK) | (isActive ? 0xB0000000u : 0x70000000u));
			list.AddPolyline(points, count, color, ImDrawFlags_Closed, 1.5f);
		}
		else
			list.AddPolyline(points, count, color, ImDrawFlags_None, isActive ? 4.0f : 2.5f);
	}
}
