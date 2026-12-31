#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/Decals.h"

// paints its material onto the meshes of the G-buffer which are inside of the box of the entity's transform: the box has
// the size of the scale and projects along the entity's +Z, the image lies in X and Y with its top at +Y.
// Foliage, transparent surfaces, view models and render textures get no decals
struct DecalComponent
{
	// saved data
	float opacity = 1.0f;
	// surfaces which are turned further away from the projection than this fade out, in radians
	float fadeStartAngle = 1.05f;
	float fadeEndAngle = 1.4f;
	float normalStrength = 1.0f; // of the normal map
	int sortOrder = 0; // higher ones are painted over lower ones

	// runtime data
	std::shared_ptr<const DecalMaterial> material; // nothing is painted without one
};
