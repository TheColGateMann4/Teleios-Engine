#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"

class Graphics;
struct aiMesh;

namespace ModelMesh
{
	// the material is set by MeshSystem before the mesh is initialized
	Mesh Build(Graphics& graphics, Entity entity, aiMesh* mesh, float scale);
}
