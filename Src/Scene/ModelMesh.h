#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Animation/SkinData.h"

#include <span>

class Graphics;
struct aiMesh;

namespace ModelMesh
{
	// the material is set by MeshSystem before the mesh is initialized
	Mesh Build(Graphics& graphics, Entity entity, aiMesh* mesh, float scale);

	// for a mesh with bones, one VertexInfluences for each vertex. Meshes with the same key share their geometry
	Mesh BuildSkinned(Graphics& graphics, Entity entity, aiMesh* mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey);
}
