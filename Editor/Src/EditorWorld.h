#pragma once
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Ecs/Registry.h"

namespace EditorWorld
{
	// the transform of an entity in the world, from the values which it and its parents have now, also before the scene
	// was updated
	inline DirectX::XMMATRIX Get(const Registry& registry, Entity entity)
	{
		DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();

		for (; !entity.IsNull(); entity = registry.Get<HierarchyComponent>(entity).parent)
			world = DirectX::XMMatrixMultiply(world, registry.Get<TransformComponent>(entity).CalculateLocalTransform());

		return world;
	}
}
