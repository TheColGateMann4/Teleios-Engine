#pragma once

#include "Animation/AnimationEvents.h"
#include "Ecs/Entity.h"

#include <cstdint>
#include <vector>

class Registry;

// an event which the animator of an entity fired, see AnimatorComponent::FiredEvent
struct SceneAnimationEvent
{
	Entity entity;
	std::uint32_t layer = 0;
	std::uint32_t clip = 0;
	AnimationEvent event; // a copy, so that it stays whatever a handler does
};

class AnimationSystem
{
public:
	// advances the animators, then moves attached entities and calculates skinning matrices and bounds.
	// events gets those which fired, by the age of their entities
	static void Update(Registry& registry, float deltaTime, std::vector<SceneAnimationEvent>* events = nullptr);
};
