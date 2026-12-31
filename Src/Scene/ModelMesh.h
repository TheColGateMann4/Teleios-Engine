#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Animation/SkinData.h"

#include <span>

class Graphics;
struct MeshData;

namespace ModelMesh
{
	// positions are scaled by the import scale. Meshes with the same key share their geometry.
	// The material is set by MeshSystem before the mesh is initialized
	Mesh Build(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, const std::string& geometryKey);

	// for a mesh with bones, one VertexInfluences for each vertex
	Mesh BuildSkinned(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey);
}
