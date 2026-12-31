#pragma once
#include "Ecs/Entity.h"

class Scene;

// properties of the particle effect of an entity, for SceneInspector
namespace ParticleInspector
{
	void Draw(Scene& scene, Entity entity);
}
