#pragma once
#include "Includes/CppIncludes.h"

#include "Ecs/Entity.h"

class Registry;

namespace TransformSystem
{
	// updates changed transforms and everything below them in the hierarchy
	// updated entities are appended to 'changed', possibly more than once
	void Update(Registry& registry, std::vector<Entity>& changed);
}
