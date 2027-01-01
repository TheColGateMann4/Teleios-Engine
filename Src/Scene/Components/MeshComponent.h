#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/Mesh.h"

class Material;

// runtime data, added to entities whose surface shaders move vertices or clip, so that their depth can change
struct SurfaceShapeComponent
{
	float boundsPadding = 0.0f; // how far in units of the mesh, added to its box
	bool changesEachFrame = false;
	std::vector<const Material*> materials; // with such a shader, kept alive by the steps of the meshes
	std::uint64_t seenRevision = 0; // of their values and textures
};

struct MeshComponent
{
	MeshComponent() = default;
	MeshComponent(MeshComponent&&) noexcept = default;
	MeshComponent& operator=(MeshComponent&&) noexcept = default;

	// deleted explicitly, EnTT would otherwise try to instantiate the copy of the vector
	MeshComponent(const MeshComponent&) = delete;
	MeshComponent& operator=(const MeshComponent&) = delete;

	// runtime data
	std::vector<Mesh> meshes; // jobs point to their steps, which stay in place when the component is moved
	BoundingBox boundingBox;
	unsigned int sceneIndex = UINT_MAX; // index into the transform buffer, stable from initialization to removal
	bool boundingBoxChanged = false; // until the new box is collected for culling
	bool initialized = false;
	bool canWait = false; // for its initialization, which is spread over updates then
};
