#pragma once
#include "Animation/AnimationSet.h"

// only for AnimationImporter
namespace GltfInterpolation
{
	// assimp 6 imports all glTF samplers as linear and drops the tangents of cubic splines.
	// Reads the keys of STEP and CUBICSPLINE channels from the .gltf file and replaces the imported ones
	void Apply(AnimationSet& set, const std::string& path);
}
