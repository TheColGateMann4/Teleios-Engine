#include "TerrainQueries.h"

#include <algorithm>
#include <cmath>

namespace
{
	struct Cell
	{
		std::uint32_t x;
		std::uint32_t z;
		float fractionX; // 0 to 1 inside of the cell
		float fractionZ;
	};

	// false for NaN too
	bool IsInside(const TerrainTileData& tile, float x, float z)
	{
		return x >= 0.0f && x <= tile.size && z >= 0.0f && z <= tile.size;
	}

	// the point has to be inside
	Cell GetCell(const TerrainTileData& tile, float x, float z, std::uint32_t count)
	{
		const float scale = static_cast<float>(count) / tile.size;
		const float gridX = x * scale;
		const float gridZ = z * scale;

		// the high edges belong to the last cells
		const std::uint32_t cellX = std::min(static_cast<std::uint32_t>(gridX), count - 1);
		const std::uint32_t cellZ = std::min(static_cast<std::uint32_t>(gridZ), count - 1);

		return { cellX, cellZ, gridX - static_cast<float>(cellX), gridZ - static_cast<float>(cellZ) };
	}

	// height differences of the triangle at the point, along X and Z over one cell, and the height at the low corner
	struct Triangle
	{
		float base;
		float slopeX;
		float slopeZ;
		Cell cell;
	};

	Triangle GetTriangle(const TerrainTileData& tile, float x, float z)
	{
		const Cell cell = GetCell(tile, x, z, tile.GetCellCount());

		const float low = tile.GetSampleHeight(cell.x, cell.z);
		const float high = tile.GetSampleHeight(cell.x + 1, cell.z + 1);

		// the diagonal goes from the low corner to the high one
		if (cell.fractionX >= cell.fractionZ)
		{
			const float corner = tile.GetSampleHeight(cell.x + 1, cell.z);

			return { low, corner - low, high - corner, cell };
		}

		const float corner = tile.GetSampleHeight(cell.x, cell.z + 1);

		return { low, high - corner, corner - low, cell };
	}
}

std::optional<float> TerrainQueries::GetHeight(const TerrainTileData& tile, float x, float z)
{
	if (!IsInside(tile, x, z))
		return std::nullopt;

	const Triangle triangle = GetTriangle(tile, x, z);

	return triangle.base + triangle.slopeX * triangle.cell.fractionX + triangle.slopeZ * triangle.cell.fractionZ;
}

std::optional<DirectX::XMFLOAT3> TerrainQueries::GetNormal(const TerrainTileData& tile, float x, float z)
{
	if (!IsInside(tile, x, z))
		return std::nullopt;

	const Triangle triangle = GetTriangle(tile, x, z);
	const float cellSize = tile.GetCellSize();

	const float normalX = -triangle.slopeX / cellSize;
	const float normalZ = -triangle.slopeZ / cellSize;
	const float length = std::sqrt(normalX * normalX + 1.0f + normalZ * normalZ);

	return DirectX::XMFLOAT3{ normalX / length, 1.0f / length, normalZ / length };
}

bool TerrainQueries::IsHole(const TerrainTileData& tile, float x, float z)
{
	if (!IsInside(tile, x, z))
		return false;

	const Cell cell = GetCell(tile, x, z, tile.GetCellCount());

	return tile.IsHoleCell(cell.x, cell.z);
}

std::optional<std::uint32_t> TerrainQueries::GetStrongestLayer(const TerrainTileData& tile, float x, float z)
{
	if (!IsInside(tile, x, z))
		return std::nullopt;

	const Cell texel = GetCell(tile, x, z, tile.weightResolution);
	std::uint32_t result = 0;

	for (std::uint32_t layer = 1; layer < tile.layers.size(); layer++)
		if (tile.GetWeight(layer, texel.x, texel.z) > tile.GetWeight(result, texel.x, texel.z))
			result = layer;

	return result;
}
