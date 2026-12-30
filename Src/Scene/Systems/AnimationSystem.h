#pragma once

class Registry;

class AnimationSystem
{
public:
	// advances the animators, then moves attached entities and calculates skinning matrices and bounds
	static void Update(Registry& registry, float deltaTime);
};
