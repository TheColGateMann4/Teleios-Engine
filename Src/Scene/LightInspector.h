#pragma once
#include "Ecs/Entity.h"

class Registry;

// properties of the lights of an entity, for SceneInspector
namespace LightInspector
{
	void Draw(Registry& registry, Entity entity);
}
