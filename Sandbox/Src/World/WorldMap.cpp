#include "WorldMap.h"

#include <algorithm>
#include <cmath>

namespace
{
	enum Layer : std::uint32_t
	{
		grassLayer,
		rockLayer,
		roadLayer,
		dirtLayer,
		layerCount
	};

	float Saturate(float value)
	{
		return std::clamp(value, 0.0f, 1.0f);
	}

	float Smooth(float low, float high, float value)
	{
		const float t = Saturate((value - low) / (high - low));

		return t * t * (3.0f - 2.0f * t);
	}

	// value noise, 0..1
	float Noise(float x, float y)
	{
		const auto hash = [](int column, int row)
			{
				std::uint32_t h = static_cast<std::uint32_t>(column) * 374761393u + static_cast<std::uint32_t>(row) * 668265263u;
				h = (h ^ (h >> 13)) * 1274126177u;

				return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
			};

		const int column = static_cast<int>(std::floor(x));
		const int row = static_cast<int>(std::floor(y));
		const float u = Smooth(0.0f, 1.0f, x - static_cast<float>(column));
		const float v = Smooth(0.0f, 1.0f, y - static_cast<float>(row));

		return std::lerp(std::lerp(hash(column, row), hash(column + 1, row), u), std::lerp(hash(column, row + 1), hash(column + 1, row + 1), u), v);
	}

	// the large hills, which the roads follow
	float GetBaseHeight(float x, float z)
	{
		return 46.0f * (Noise(x / 330.0f + 7.0f, z / 330.0f + 3.0f) - 0.5f) + 9.0f * (Noise(x / 120.0f, z / 120.0f + 11.0f) - 0.5f);
	}
}

float WorldMap::GetRoadZ(float x)
{
	return 128.0f + 70.0f * std::sin(x / 260.0f);
}

float WorldMap::GetCrossRoadX(float z)
{
	return -300.0f + 60.0f * std::sin(z / 230.0f);
}

float WorldMap::GetRiverX(float z)
{
	return 384.0f + 90.0f * std::sin(z / 300.0f);
}

float WorldMap::GetHeight(float x, float z)
{
	float height = GetBaseHeight(x, z) + 6.0f * (Noise(x / 60.0f, z / 60.0f) - 0.5f) + 1.2f * (Noise(x / 17.0f, z / 17.0f + 9.0f) - 0.5f) + 0.25f * Noise(x / 4.0f, z / 4.0f);

	height -= 10.0f * (1.0f - Smooth(6.0f, 55.0f, std::abs(x - GetRiverX(z))));

	// the ground is flat around the hole, so that the cellar fits below
	const float holeDistance = std::hypot(x - holeX, z - holeZ);

	if (holeDistance < 26.0f)
		height = std::lerp(GetBaseHeight(holeX, holeZ), height, Smooth(12.0f, 26.0f, holeDistance));

	// the roads are level across, the main one crosses the river on a dam
	const float crossDistance = std::abs(x - GetCrossRoadX(z));

	if (crossDistance < 22.0f)
		height = std::lerp(GetBaseHeight(GetCrossRoadX(z), z), height, Smooth(5.0f, 22.0f, crossDistance));

	const float roadDistance = std::abs(z - GetRoadZ(x));

	if (roadDistance < 24.0f)
		height = std::lerp(GetBaseHeight(x, GetRoadZ(x)), height, Smooth(6.0f, 24.0f, roadDistance));

	return height;
}

float WorldMap::GetCorner(int region)
{
	return origin + static_cast<float>(region) * regionSize;
}

TerrainTileData WorldMap::CreateTile(int regionX, int regionZ)
{
	// textures of the samples which come with the engine
	const std::string folder = "Assets/Models/sponza/textures/";

	std::vector<TerrainLayer> layers(layerCount);
	layers[grassLayer] = { "Grass", folder + "sponza_ceiling_a_diff.png", folder + "sponza_ceiling_ddn.jpg", "", 4.0f, { 0.32f, 0.62f, 0.2f }, true };
	layers[rockLayer] = { "Rock", folder + "spnza_bricks_a_diff.png", folder + "spnza_bricks_a_ddn.png", "", 8.0f, { 0.75f, 0.75f, 0.8f } };
	layers[roadLayer] = { "Road", folder + "sponza_floor_a_diff.png", folder + "sponza_floor_ddn.jpg", "", 4.0f, { 1.0f, 0.92f, 0.8f } };
	layers[dirtLayer] = { "Dirt", folder + "sponza_ceiling_a_diff.png", folder + "sponza_ceiling_ddn.jpg", "", 8.0f, { 0.6f, 0.4f, 0.22f }, true };

	TerrainTileData tile = TerrainTileData::Create(regionSize, tileSamples, lowestHeight, heightRange, std::move(layers));

	const float cornerX = GetCorner(regionX);
	const float cornerZ = GetCorner(regionZ);
	const float cellSize = tile.GetCellSize();

	for (std::uint32_t z = 0; z < tile.heightSamples; z++)
		for (std::uint32_t x = 0; x < tile.heightSamples; x++)
			tile.SetSampleHeight(x, z, GetHeight(cornerX + static_cast<float>(x) * cellSize, cornerZ + static_cast<float>(z) * cellSize));

	const float texelSize = regionSize / static_cast<float>(tile.weightResolution);

	for (std::uint32_t z = 0; z < tile.weightResolution; z++)
		for (std::uint32_t x = 0; x < tile.weightResolution; x++)
		{
			const float worldX = cornerX + (static_cast<float>(x) + 0.5f) * texelSize;
			const float worldZ = cornerZ + (static_cast<float>(z) + 0.5f) * texelSize;

			// a texel is a cell here, whose samples give the steepness
			const float low = tile.GetSampleHeight(x, z);
			const float alongX = tile.GetSampleHeight(x + 1, z) + tile.GetSampleHeight(x + 1, z + 1) - low - tile.GetSampleHeight(x, z + 1);
			const float alongZ = tile.GetSampleHeight(x, z + 1) + tile.GetSampleHeight(x + 1, z + 1) - low - tile.GetSampleHeight(x + 1, z);
			const float steepness = 0.5f * std::hypot(alongX, alongZ) / cellSize;

			const float roadDistance = (std::min)(std::abs(worldZ - GetRoadZ(worldX)), std::abs(worldX - GetCrossRoadX(worldZ)));
			const float road = 1.0f - Smooth(3.5f, 5.0f, roadDistance + Noise(worldX, worldZ) - 0.5f);
			const float rock = Smooth(0.45f, 0.75f, steepness);
			const float river = 1.0f - Smooth(9.0f, 20.0f, std::abs(worldX - GetRiverX(worldZ)) + 8.0f * Noise(worldX / 9.0f, worldZ / 9.0f));
			const float dirt = Saturate(Smooth(0.6f, 0.8f, Noise(worldX / 23.0f + 20.0f, worldZ / 23.0f)) + river
				+ (1.0f - Smooth(6.0f, 10.0f, std::hypot(worldX - holeX, worldZ - holeZ))));

			float weights[layerCount] = {};
			weights[roadLayer] = road;
			weights[rockLayer] = rock * (1.0f - road);
			weights[dirtLayer] = dirt * (1.0f - road) * (1.0f - weights[rockLayer]);
			weights[grassLayer] = Saturate(1.0f - road - weights[rockLayer] - weights[dirtLayer]);

			for (std::uint32_t layer = 0; layer < layerCount; layer++)
				tile.SetWeight(layer, x, z, static_cast<std::uint8_t>(Saturate(weights[layer]) * 255.0f + 0.5f));
		}

	tile.NormalizeWeights();

	for (std::uint32_t z = 0; z < tile.GetCellCount(); z++)
		for (std::uint32_t x = 0; x < tile.GetCellCount(); x++)
			if (std::abs(cornerX + (static_cast<float>(x) + 0.5f) * cellSize - holeX) < holeHalfSize
				&& std::abs(cornerZ + (static_cast<float>(z) + 0.5f) * cellSize - holeZ) < holeHalfSize)
				tile.SetHole(x, z, true);

	return tile;
}
