#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/Mesh.h"

class RootSignatureConstants;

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
	unsigned int sceneIndex = 0; // index into the transform buffer, assigned every frame
	std::shared_ptr<RootSignatureConstants> sceneIndexConstant;
	DirectX::XMMATRIX lastWorldMatrix = {}; // of the last frame, to notice moved shadow casters
	bool initialized = false;
};
