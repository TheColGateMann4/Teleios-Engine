#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Mesh.h"
#include "Animation/SkinData.h"
#include "Graphics/Core/PreparedResources.h"

#include <span>

class Graphics;
struct MeshData;
struct ModelData;

namespace ModelMesh
{
	// positions are scaled by the import scale. Meshes with the same key share their geometry.
	// The material is set by MeshSystem before the mesh is initialized
	Mesh Build(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, const std::string& geometryKey);

	// for a mesh with bones, one VertexInfluences for each vertex
	Mesh BuildSkinned(Graphics& graphics, Entity entity, const MeshData& mesh, float scale, std::span<const VertexInfluences> influences, const std::string& geometryKey);

	// for loading in the background, without influences the mesh is not skinned.
	// Puts the vertices and indices together in a job, which Build or CreateBuffers takes. The mesh and the influences are
	// part of the model, which the job holds. Nothing is done for a mesh whose buffers exist. Only from the main thread
	PreparedHandle Prepare(Graphics& graphics, JobSystem& jobs, std::shared_ptr<const ModelData> model, const MeshData& mesh, float scale,
		std::span<const VertexInfluences> influences, const std::string& geometryKey, JobPriority priority);

	// the buffers which Build would create, they are shared while what this returns is held
	std::vector<std::shared_ptr<const void>> CreateBuffers(Graphics& graphics, const MeshData& mesh, float scale,
		std::span<const VertexInfluences> influences, const std::string& geometryKey);
}
