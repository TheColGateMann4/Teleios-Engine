#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/Mesh.h"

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
