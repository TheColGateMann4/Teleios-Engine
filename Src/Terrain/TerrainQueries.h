#pragma once
#include "Terrain/TerrainTileData.h"

#include <optional>

// questions about a point of a tile, x and z in metres from its corner. The tile has to be valid (TerrainTileData::Validate).
// None of them allocates. Outside of the tile there is nothing, its edges are inside
namespace TerrainQueries
{
	// on the triangles of the collider, also where there is a hole
	std::optional<float> GetHeight(const TerrainTileData& tile, float x, float z);

	// of the triangle at the point, to the upper side
	std::optional<DirectX::XMFLOAT3> GetNormal(const TerrainTileData& tile, float x, float z);

	// false outside
	bool IsHole(const TerrainTileData& tile, float x, float z);

	// layer with the largest weight in the texel at the point, the first one of equal ones
	std::optional<std::uint32_t> GetStrongestLayer(const TerrainTileData& tile, float x, float z);
}
