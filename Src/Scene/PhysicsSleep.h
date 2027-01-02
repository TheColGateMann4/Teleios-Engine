#pragma once
#include "Ecs/Entity.h"
#include "Scene/ComponentTypes.h"

class Scene;

// sleep of dynamic bodies which is saved with scenes and fragments, so that a resting stack doesn't settle again
namespace PhysicsSleep
{
	// of the component type which is written for a dynamic body which sleeps. Prefabs leave it out
	ComponentType CreateComponentType();

	// see PhysicsBody::RestoreSleep, nothing happens for an entity without a body
	void Restore(Scene& scene, Entity entity);
}
