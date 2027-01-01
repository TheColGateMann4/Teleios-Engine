#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Scene/MeshGeometry.h"

#include <span>

class Graphics;

// GPU meshes from vertices and indices. The material is set by MeshSystem before the mesh is initialized
namespace GeneratedMesh
{
	Mesh Build(Graphics& graphics, Entity entity, const MeshGeometry& geometry);

	// what basic shapes and generated meshes have in common. Buffers are cached by the name: while there are ones of
	// that name the data is not read, so a name must always stand for the same data. colors are empty or one for each vertex
	Mesh BuildFromVertices(Graphics& graphics, Entity entity, const std::string& name, std::span<const MeshVertex> vertices,
		std::span<const DirectX::XMFLOAT4> colors, std::span<const std::uint32_t> indices, const BoundingBox& boundingBox);
}
