#pragma once
#include "Ecs/Entity.h"

class Scene;

// sections for the levels of detail, foliage, decals and water of an entity, for SceneInspector
namespace WorldInspector
{
	void Draw(Scene& scene, Entity entity);
}
