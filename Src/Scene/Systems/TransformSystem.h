#pragma once

class Registry;

namespace TransformSystem
{
	// local matrices first, then parent and world matrices down the hierarchy
	void Update(Registry& registry);
}
