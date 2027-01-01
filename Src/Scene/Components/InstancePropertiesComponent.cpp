#include "InstancePropertiesComponent.h"

#include "Ecs/Registry.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/MeshSourceComponent.h"

size_t SetInstancePropertiesInHierarchy(Registry& registry, Entity root, const InstancePropertiesComponent& properties)
{
	size_t count = 0;
	std::vector<Entity> pending = { root };

	while (!pending.empty())
	{
		const Entity entity = pending.back();
		pending.pop_back();

		// without Graphics there are only the sources of meshes
		if (registry.Has<MeshComponent>(entity) || registry.Has<MeshSourceComponent>(entity))
		{
			if (InstancePropertiesComponent* component = registry.TryGet<InstancePropertiesComponent>(entity))
				*component = properties;
			else
				registry.Add<InstancePropertiesComponent>(entity, properties);

			count++;
		}

		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			pending.insert(pending.end(), hierarchy->children.begin(), hierarchy->children.end());
	}

	return count;
}
