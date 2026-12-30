#pragma once
#include "Ecs/Registry.h"
#include "Scene/Components/IdComponent.h"

#include <algorithm>

// entities with component T, oldest first. EnTT doesn't iterate in creation order
template<class T>
std::vector<Entity> GetEntitiesByAge(const Registry& registry)
{
	std::vector<Entity> entities;

	registry.ForEach<T>([&](Entity entity, auto&& ...) { entities.push_back(entity); });

	std::sort(entities.begin(), entities.end(),
		[&](Entity first, Entity second)
		{
			return registry.Get<IdComponent>(first).id < registry.Get<IdComponent>(second).id;
		});

	return entities;
}
