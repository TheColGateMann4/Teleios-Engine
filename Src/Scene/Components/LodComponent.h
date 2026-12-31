#pragma once
#include "Includes/CppIncludes.h"

struct LodLevel
{
	// smallest size on the screen, as a part of its height, at which the level is shown
	float minScreenSize = 0.0f;
	std::vector<unsigned int> meshes; // indices into MeshComponent::meshes which the level shows
};

// levels of detail of a MeshComponent. Has to be added before its meshes are initialized
struct LodComponent
{
	// saved data: finest first, with falling sizes. Below the last one nothing is drawn. Later changes have no effect
	std::vector<LodLevel> levels;

	// runtime data
	bool initialized = false;
};
