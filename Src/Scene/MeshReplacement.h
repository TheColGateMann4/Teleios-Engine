#pragma once
#include "Includes/CppIncludes.h"

#include "Ecs/Entity.h"

class Graphics;
class LodSelection;
class Registry;

namespace MeshReplacement
{
	// for the start of an update, before passes prepare their draws: removes the jobs of the meshes which a
	// MeshReplacementComponent replaces, retires their resources and hands the new ones to MeshSystem.
	// The entity keeps its scene index, and with it its transform of the last frame. indexCount is the one of the scene indices
	// An empty replacement takes the meshes away: the MeshComponent is removed and its scene index returned, to be released
	std::vector<unsigned int> Apply(Graphics& graphics, Registry& registry, unsigned int indexCount, std::vector<unsigned int>& changedCasters,
		LodSelection& lods);

	// how many meshes the entity has after the next update
	size_t GetMeshCount(const Registry& registry, Entity entity);
}
