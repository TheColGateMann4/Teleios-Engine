#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"

#include <span>

// grass and other small plants: many copies of a few meshes, which are not entities. No GPU, so it is covered by tests

struct FoliageVertex // has to match VS_Foliage.hlsl
{
	DirectX::XMFLOAT3 position;
	DirectX::XMFLOAT3 normal;
};

// one mesh of a field, standing on the origin
struct FoliageKind
{
	std::vector<FoliageVertex> vertices; // triangle list, seen from both sides
	float weight = 1.0f; // share of the copies
	DirectX::XMFLOAT3 baseColor = { 0.05f, 0.14f, 0.02f };
	DirectX::XMFLOAT3 tipColor = { 0.25f, 0.42f, 0.07f };
	float minScale = 0.7f;
	float maxScale = 1.3f;
};

// what is under a point of the area
struct FoliageSurface
{
	float height = 0.0f;
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	bool allowed = true;
};

struct FoliageScatterSettings
{
	DirectX::XMFLOAT2 areaMin = { -50.0f, -50.0f }; // world X and Z
	DirectX::XMFLOAT2 areaMax = { 50.0f, 50.0f };
	float density = 5.0f; // copies for each square meter, before the surface refuses any
	float minNormalY = 0.0f; // steeper ground stays bare
	float cellSize = 8.0f; // side of the squares which are culled and thinned as one
	std::uint32_t seed = 1;
};

struct FoliageInstance // has to match VS_Foliage.hlsl
{
	DirectX::XMFLOAT3 position;
	float angle; // around Y
	float scale;
	float rank; // 0..1, place in the random order of its cell. Thinning removes the highest first
	float variation; // 0..1, of the color and the sway
	float padding;
};

struct FoliageCell
{
	BoundingBox bounds; // of everything its copies can cover
	std::uint32_t firstInstance = 0;
	std::uint32_t instanceCount = 0;
	std::uint32_t kind = 0;
};

// copies in the order of their cells, cells by kind and then by place. Constant once made
struct FoliageField
{
	std::vector<FoliageKind> kinds;
	std::vector<FoliageInstance> instances;
	std::vector<FoliageCell> cells;
};

// how a field is drawn, may change at any time
struct FoliageSettings
{
	float fullDensityDistance = 20.0f; // closer than this all copies are drawn
	float endDistance = 80.0f; // nothing is drawn beyond
	float endDensity = 0.25f; // share of copies which is left at the end distance
	float fadeDistance = 15.0f; // before the end, over which the copies shrink to nothing
	float windStrength = 0.08f; // sway of the tips in meters
	float windSpeed = 1.6f;
	float roughness = 0.85f;
};

namespace Foliage
{
	// part of the ranks over which a copy shrinks before thinning removes it, has to match VS_Foliage.hlsl
	constexpr float thinningBand = 0.1f;

	struct Draw
	{
		std::uint32_t kind = 0;
		std::uint32_t firstInstance = 0;
		std::uint32_t instanceCount = 0;
	};

	// the same settings, kinds and surface give the same field. Without 'surface' the ground is flat at height 0
	FoliageField Scatter(const FoliageScatterSettings& settings, std::vector<FoliageKind> kinds, const std::function<FoliageSurface(float x, float z)>& surface = {});

	// blades which lean outwards from a common foot
	std::vector<FoliageVertex> CreateGrassTuft(unsigned int bladeCount, float height, float bladeWidth, float spread, std::uint32_t seed = 1);

	// share of the copies which is drawn at a distance, without the shrinking at the end
	float GetDensity(const FoliageSettings& settings, float distance);

	// copies of a cell which have to be drawn for that density, from the first one on
	std::uint32_t GetDrawnCount(std::uint32_t instanceCount, float density);

	// appends the draws of the cells inside the frustum and the end distance, runs of whole cells as one
	void GetDraws(const FoliageField& field, const FoliageSettings& settings, const Frustum& frustum, DirectX::XMFLOAT3 cameraPosition, std::vector<Draw>& draws);
}
