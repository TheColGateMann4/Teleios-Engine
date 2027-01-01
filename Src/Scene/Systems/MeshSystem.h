#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Ecs/Entity.h"

#include <limits>

class Graphics;
class Registry;
class Scene;
class BoundingBox;
class SceneIndexAllocator;
class LodSelection;
class MirroredObjects;
struct MeshComponent;
struct SurfaceShapeComponent;

namespace MeshSystem
{
	void UpdateBoundingBox(MeshComponent& mesh);

	// the entity or one of its ancestors has a ViewModelComponent
	bool IsViewModel(const Registry& registry, Entity entity);

	// throws if an initialized lit mesh has become a view model, or stopped being one
	void CheckViewModels(Registry& registry);

	// throws if a LodComponent was added after the meshes of its entity were initialized
	void CheckLevelsOfDetail(Registry& registry);

	// resolves materials, initializes meshes which are new, assigns their scene indices and submits their jobs. True if there were any
	// new meshes and ones whose bounding box changed are appended to 'changed'
	bool InitializeNewMeshes(Graphics& graphics, Scene& scene, SceneIndexAllocator& sceneIndices, std::vector<Entity>& changed, LodSelection& lods,
		double milliseconds = std::numeric_limits<double>::infinity());

	// for each changed entity whose world matrix or bounding box differs, writes matrix and world space bounds at its scene index
	// and appends the index to 'changedIndices'. Unused indices keep any value
	// indices of meshes which cast a shadow are also appended to 'changedCasters'
	// 'lods' gets the new bounds of the objects which it knows, 'mirrored' whether the written matrices mirror
	void CollectChanges(Registry& registry, const std::vector<Entity>& changed, unsigned int indexCount,
		std::vector<DirectX::XMMATRIX>& transforms, std::vector<BoundingBox>& bounds, std::vector<unsigned int>& changedIndices, std::vector<unsigned int>& changedCasters, LodSelection* lods = nullptr, MirroredObjects* mirrored = nullptr);

	// a mesh of it is drawn into shadow maps
	bool CastsShadow(MeshComponent& mesh);

	// true if the surface shaders of the mesh may now cover other pixels than at the last call
	bool HasSurfaceShapeChanged(SurfaceShapeComponent& shape);
}
