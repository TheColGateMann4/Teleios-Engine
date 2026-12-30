#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"

// changed through Scene::SetParent, which keeps both sides in sync
struct HierarchyComponent
{
	// saved data
	Entity parent;
	std::vector<Entity> children;
};
