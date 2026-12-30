#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

class Graphics;
class Registry;
class Scene;
class Frustum;
struct MeshComponent;

namespace MeshSystem
{
	void UpdateBoundingBox(MeshComponent& mesh);

	// resolves materials, initializes meshes which are new and submits their jobs. True if there were any
	bool InitializeNewMeshes(Graphics& graphics, Scene& scene);

	// assigns transform buffer indices and collects world matrices in that order
	// true if a mesh which casts a shadow moved or is new
	bool AssignSceneIndices(Registry& registry, std::vector<DirectX::XMMATRIX>& transforms);

	// indexed by MeshComponent::sceneIndex
	void UpdateVisibility(const Registry& registry, const Frustum& frustum, std::vector<bool>& visibility);
}
