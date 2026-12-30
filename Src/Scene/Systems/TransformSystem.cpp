#include "TransformSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"

namespace
{
	void UpdateWorldMatrices(Registry& registry, Entity entity, DirectX::XMMATRIX parentMatrix)
	{
		TransformComponent& transform = registry.Get<TransformComponent>(entity);

		transform.SetParentTransform(parentMatrix);

		for (const Entity child : registry.Get<HierarchyComponent>(entity).children)
			UpdateWorldMatrices(registry, child, transform.GetWorldTransform());
	}
}

void TransformSystem::Update(Registry& registry)
{
	registry.ForEach<TransformComponent>([](Entity, TransformComponent& transform)
		{
			transform.UpdateLocalTransformIfNeeded();
		});

	registry.ForEach<HierarchyComponent>([&](Entity entity, HierarchyComponent& hierarchy)
		{
			if (hierarchy.parent.IsNull())
				UpdateWorldMatrices(registry, entity, DirectX::XMMatrixIdentity());
		});
}
