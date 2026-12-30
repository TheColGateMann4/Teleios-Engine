#include "TransformSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <ranges>

namespace
{
	void UpdateWorldMatrices(Registry& registry, Entity entity, DirectX::XMMATRIX parentMatrix, std::vector<Entity>& changed)
	{
		TransformComponent& transform = registry.Get<TransformComponent>(entity);

		transform.UpdateWorldTransform(parentMatrix);
		changed.push_back(entity);

		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			for (const Entity child : hierarchy->children)
				UpdateWorldMatrices(registry, child, transform.GetWorldTransform(), changed);
	}
}

void TransformSystem::Update(Registry& registry, std::vector<Entity>& changed)
{
	std::vector<Entity> outdated;

	registry.ForEach<TransformComponent>([&](Entity entity, const TransformComponent& transform)
		{
			if (transform.IsChanged())
				outdated.push_back(entity);
		});

	// newest entities come first in ForEach, reversed parents mostly come before their children
	for (const Entity entity : std::views::reverse(outdated))
	{
		// already updated together with an ancestor
		if (!registry.Get<TransformComponent>(entity).IsChanged())
			continue;

		DirectX::XMMATRIX parentMatrix = DirectX::XMMatrixIdentity();

		// an outdated parent is updated later, which updates this entity again
		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			if (!hierarchy->parent.IsNull())
				parentMatrix = registry.Get<TransformComponent>(hierarchy->parent).GetWorldTransform();

		UpdateWorldMatrices(registry, entity, parentMatrix, changed);
	}
}

DirectX::XMMATRIX TransformSystem::CalculateWorldMatrix(const Registry& registry, Entity entity)
{
	DirectX::XMMATRIX worldMatrix = registry.Get<TransformComponent>(entity).CalculateLocalTransform();

	for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
		worldMatrix = worldMatrix * registry.Get<TransformComponent>(parent).CalculateLocalTransform();

	return worldMatrix;
}
