#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/Mesh.h"

// runtime data: meshes which take the place of those of the MeshComponent at the start of the next update,
// see MeshReplacement. Added by EntityFactory::SetMesh
struct MeshReplacementComponent
{
	MeshReplacementComponent() = default;
	MeshReplacementComponent(MeshReplacementComponent&&) noexcept = default;
	MeshReplacementComponent& operator=(MeshReplacementComponent&&) noexcept = default;

	// deleted explicitly, as in MeshComponent
	MeshReplacementComponent(const MeshReplacementComponent&) = delete;
	MeshReplacementComponent& operator=(const MeshReplacementComponent&) = delete;

	std::vector<Mesh> meshes;
};
