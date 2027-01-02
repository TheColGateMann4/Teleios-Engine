#pragma once
#include "Scene/Foliage.h"
#include "Terrain/TerrainTileData.h"

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

// plants which are painted on a tile of terrain: a list of kinds, and for each one a map of how densely it grows.
// Only the maps and kinds are saved, the copies are scattered from them and the ground (PaintedFoliageSystem), so that
// they follow sculpting, holes and paint. No GPU

// one sort of plant. Constant once made: a change makes another one
struct FoliagePaintKind
{
	std::string name;
	std::string model; // source of the asset the mesh was taken from, empty for a shape made in code. Only for editors
	std::vector<FoliageVertex> vertices; // triangle list, standing on the origin

	float density = 4.0f; // copies for each square metre where the map is full
	float minScale = 0.7f;
	float maxScale = 1.3f;
	DirectX::XMFLOAT3 baseColor = { 0.05f, 0.14f, 0.02f };
	DirectX::XMFLOAT3 tipColor = { 0.25f, 0.42f, 0.07f };

	// where it grows, whatever was painted
	float maxSlope = 40.0f; // degrees
	float minHeight = -TerrainTileData::maxHeight; // of the world
	float maxHeight = TerrainTileData::maxHeight;
	std::string layer; // name of the terrain layer it grows on, empty for all ground
	float minLayerWeight = 0.5f; // 0 to 1

	float drawDistance = 80.0f; // metres, thinned out towards it

	// throws with the reason
	void Validate() const;
};

struct PaintedFoliage
{
	static constexpr std::uint32_t maxKinds = 16;
	static constexpr std::uint32_t maxResolution = 512;
	static constexpr float maxDensity = 100.0f;

	// texels over the tile. One byte each, row after row along X, the rows follow in +Z. Shared between versions
	using Map = std::vector<std::uint8_t>;

	struct Entry
	{
		std::shared_ptr<const FoliagePaintKind> kind;
		std::shared_ptr<const Map> density; // null: none anywhere
	};

	std::uint32_t resolution = 128; // texels per side
	std::vector<Entry> entries;

	void Validate() const;

	// bytes of the object and its maps, without the shared kinds
	size_t GetMemorySize() const;

	// 0 to 1, between the middles of the texels. x and z in metres from the corner of the tile
	float GetDensity(size_t entry, float x, float z, float tileSize) const;
};

namespace PaintedFoliageScatter
{
	// squares of about this size are scattered and replaced on their own
	constexpr float squareSize = 32.0f;

	std::uint32_t GetSquaresPerSide(float tileSize);

	// the copies of one kind in one square of the tile whose corner is at 'position'. Null if there is none.
	// The same tile, maps and kind give the same copies, and more density only adds some
	std::shared_ptr<const FoliageField> ScatterSquare(const TerrainTileData& tile, DirectX::XMFLOAT3 position, const PaintedFoliage& paint,
		size_t entry, std::uint32_t squareX, std::uint32_t squareZ);

	// how a field of the kind is drawn: 'common' with the distances of the kind
	FoliageSettings GetSettings(const FoliagePaintKind& kind, const FoliageSettings& common);
}
