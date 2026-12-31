#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/Foliage.h"

// a field of grass or other small plants, at the place where it was scattered: the transform of the entity is not used.
// Lit through the G-buffer, casts no shadows and isn't drawn into render textures
struct FoliageComponent
{
	// saved data
	FoliageSettings settings;

	// runtime data, constant. Another field replaces the copies
	std::shared_ptr<const FoliageField> field;
};
