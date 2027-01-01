#pragma once
#include "Includes/CppIncludes.h"

class Graphics;
class Registry;

namespace MeshReplacement
{
	// for the start of an update, before passes prepare their draws: removes the jobs of the meshes which a
	// MeshReplacementComponent replaces, retires their resources and hands the new ones to MeshSystem.
	// The entity keeps its scene index, and with it its transform of the last frame. indexCount is the one of the scene indices
	void Apply(Graphics& graphics, Registry& registry, unsigned int indexCount, std::vector<unsigned int>& changedCasters);
}
