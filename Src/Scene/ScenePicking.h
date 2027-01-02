#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"
#include "Graphics/Core/OcclusionPrimitives.h" // BoundingBox, plain math

#include <functional>
#include <span>
#include <unordered_map>

class Scene;
struct CameraComponent;
struct ModelData;
struct TerrainTileData;

// what a camera shows in the window. Points of it are pixels of the client area from its top left corner, as
// Input::GetMousePosition and ImGui give them: the window is DPI aware, so there is nothing to scale
struct ScreenView
{
	DirectX::XMFLOAT4X4 view = {};
	DirectX::XMFLOAT4X4 projection = {}; // without the jitter of upscaling
	DirectX::XMFLOAT2 size = {};
};

struct PickRay
{
	DirectX::XMFLOAT3 origin = {}; // on the near plane
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f }; // of length 1
};

struct RayHit
{
	float distance = 0.0f; // from the origin of the ray
	std::optional<DirectX::XMFLOAT3> normal; // of length 1, towards the side the ray comes from
};

// math of rays and the screen, which needs neither a scene nor a GPU
namespace ScenePicking
{
	// of the camera as it was updated last, with the size of the window (Graphics::GetWidth and GetHeight)
	ScreenView GetView(const CameraComponent& camera, unsigned int width, unsigned int height);

	// throws for a view without a camera matrix, such as of a camera which was never updated
	PickRay GetRay(const ScreenView& view, DirectX::XMFLOAT2 point);

	// for icons and labels: x and y are a point of the window, which may lie outside of it, z is the depth from the camera.
	// Nothing behind the near plane
	std::optional<DirectX::XMFLOAT3> ToScreen(const ScreenView& view, DirectX::XMFLOAT3 position);

	// length in the world which covers that many pixels at the depth of the position, 0 behind the camera
	float GetWorldSize(const ScreenView& view, DirectX::XMFLOAT3 position, float pixels);

	// at distance 0 and without a normal from inside
	std::optional<RayHit> IntersectBox(const PickRay& ray, const BoundingBox& box);
	std::optional<RayHit> IntersectSphere(const PickRay& ray, DirectX::XMFLOAT3 center, float radius);

	// nearest of the triangles, from both sides. The transform places the vertices in the world
	std::optional<RayHit> IntersectTriangles(const PickRay& ray, std::span<const DirectX::XMFLOAT3> positions,
		std::span<const std::uint32_t> indices, const DirectX::XMMATRIX& transform);

	// the triangles of the collider, without the holes. The corner is the position of the entity of the tile
	std::optional<RayHit> IntersectTerrain(const PickRay& ray, const TerrainTileData& tile, DirectX::XMFLOAT3 corner);
}

enum class PickAccuracy
{
	Triangle, // on the surface which is drawn
	Box, // on the box around the mesh: skinned meshes, moving surface shaders and meshes without triangles in memory
	Marker // on the sphere around an entity which shows no mesh
};

struct PickHit
{
	Entity entity;
	float distance = 0.0f; // from the origin of the ray
	DirectX::XMFLOAT3 point = {};
	std::optional<DirectX::XMFLOAT3> normal;
	PickAccuracy accuracy = PickAccuracy::Triangle;
	unsigned int mesh = 0; // which mesh of the entity, 0 if that isn't known, as with a box
};

struct PickOptions
{
	// radius in pixels of the sphere around entities without a mesh (lights, cameras, decals, sounds, empty ones), 0 leaves them out
	float markerRadius = 12.0f;
	// false leaves an entity out, every entity is asked if empty
	std::function<bool(Entity)> isPickable;
};

// finds what is under a point of the window. Reads only data in system memory, so it also works on a scene without GPU.
// Keeps the triangles of the models it had to load
class ScenePicker
{
public:
	// everything the ray hits, nearest first. Uses the transforms and boxes of the last update of the scene
	std::vector<PickHit> Pick(const Scene& scene, const ScreenView& view, DirectX::XMFLOAT2 point, const PickOptions& options = {});

	// after models were imported again
	void Clear();

private:
	std::optional<RayHit> IntersectMeshes(const Scene& scene, Entity entity, const PickRay& ray, PickAccuracy& accuracy, bool& hasMesh,
		unsigned int& hitMesh);

	// nullptr if it can't be loaded
	const ModelData* GetModel(const std::string& path);

private:
	std::unordered_map<std::string, std::shared_ptr<const ModelData>> m_models;
};
