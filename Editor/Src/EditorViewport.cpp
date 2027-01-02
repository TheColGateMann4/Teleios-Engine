#include "EditorViewport.h"

#include "Scene/Scene.h"
#include "Scene/ScenePicking.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <cmath>

Entity ResolvePick(const EditorDocument& document, Entity hit)
{
	const Registry& registry = document.GetScene().GetRegistry();

	if (!document.IsListed(hit))
		return {};

	Entity root = hit;

	for (Entity current = hit; !current.IsNull(); current = registry.Get<HierarchyComponent>(current).parent)
		if (registry.Has<ModelComponent>(current) || registry.Has<PrefabComponent>(current))
			root = current;

	if (root == hit || document.GetSelection().size() != 1)
		return root;

	// is the selected one the root or inside of it?
	for (Entity current = document.Find(document.GetSelection().front()); !current.IsNull(); current = registry.Get<HierarchyComponent>(current).parent)
		if (current == root)
			return hit;

	return root;
}

DirectX::XMFLOAT3 FindSurface(ScenePicker& picker, const Scene& scene, const ScreenView& view, DirectX::XMFLOAT2 point,
	const std::function<bool(Entity)>& isPickable)
{
	PickOptions options;
	options.markerRadius = 0.0f;
	options.isPickable = isPickable;

	const std::vector<PickHit> hits = picker.Pick(scene, view, point, options);

	if (!hits.empty())
		return hits.front().point;

	const PickRay ray = ScenePicking::GetRay(view, point);

	// the ground, unless it is seen so flatly that it would be far away
	float distance = ray.direction.y != 0.0f ? -ray.origin.y / ray.direction.y : -1.0f;

	if (distance <= 0.0f || distance > 60.0f)
		distance = 8.0f;

	return { ray.origin.x + ray.direction.x * distance, ray.origin.y + ray.direction.y * distance, ray.origin.z + ray.direction.z * distance };
}

std::optional<EditorSphere> GetBoundingSphere(const Scene& scene, std::span<const Entity> entities)
{
	const Registry& registry = scene.GetRegistry();

	BoundingBox box;
	std::vector<Entity> open(entities.begin(), entities.end());

	while (!open.empty())
	{
		const Entity entity = open.back();
		open.pop_back();

		if (!scene.IsAlive(entity))
			continue;

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(entity).children;
		open.insert(open.end(), children.begin(), children.end());

		const MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

		if (mesh != nullptr && mesh->initialized && mesh->sceneIndex < scene.GetWorldBounds().size())
		{
			const BoundingBox& bounds = scene.GetWorldBounds()[mesh->sceneIndex];

			if (bounds.min.x <= bounds.max.x)
			{
				box.Add(bounds);
				continue;
			}
		}

		// of a model only the entities with meshes say where it is
		if (!children.empty())
			continue;

		DirectX::XMFLOAT3 position = registry.Get<TransformComponent>(entity).GetPosition();

		// the parents of the local position, the world transform may not be updated yet
		if (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull())
		{
			DirectX::XMVECTOR value = DirectX::XMLoadFloat3(&position);

			for (; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
				value = DirectX::XMVector3Transform(value, registry.Get<TransformComponent>(parent).CalculateLocalTransform());

			DirectX::XMStoreFloat3(&position, value);
		}

		box.Add(BoundingBox({ position.x - 0.5f, position.y - 0.5f, position.z - 0.5f }, { position.x + 0.5f, position.y + 0.5f, position.z + 0.5f }));
	}

	if (box.min.x > box.max.x)
		return std::nullopt;

	EditorSphere sphere;
	sphere.center = { (box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f };
	sphere.radius = 0.5f * std::sqrt((box.max.x - box.min.x) * (box.max.x - box.min.x) + (box.max.y - box.min.y) * (box.max.y - box.min.y)
		+ (box.max.z - box.min.z) * (box.max.z - box.min.z));

	return sphere;
}

DirectX::XMFLOAT3 GetViewPosition(const EditorSphere& sphere, DirectX::XMFLOAT3 direction, float fovAngleY)
{
	const float distance = (std::max)(sphere.radius / std::sin(fovAngleY * 0.5f), 1.0f);

	DirectX::XMFLOAT3 position;
	DirectX::XMStoreFloat3(&position, DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&sphere.center),
		DirectX::XMVectorScale(DirectX::XMVector3Normalize(DirectX::XMLoadFloat3(&direction)), distance)));

	return position;
}
