#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Terrain/TerrainTileData.h"

// the shape of the land of the world sample: one continuous landscape over 8x8 regions of 256 m, with hills, a dry
// river bed, two roads and a cellar below a hole. Everything follows from the place, so neighbouring tiles agree
namespace WorldMap
{
	constexpr float regionSize = 256.0f;
	constexpr int regionsPerSide = 8;
	constexpr float origin = -1024.0f; // of both x and z, the map is centred

	constexpr std::uint32_t tileSamples = 257;
	constexpr float lowestHeight = -48.0f;
	constexpr float heightRange = 96.0f;

	constexpr float holeX = 70.0f;
	constexpr float holeZ = 40.0f;
	constexpr float holeHalfSize = 3.0f; // whole cells, so its edges are straight
	constexpr float cellarDepth = 6.0f;

	// the car starts beside the main road
	constexpr float carStartX = -40.0f;

	// ends of the drive of "-cross", more than six regions apart
	constexpr float crossStartX = -800.0f;
	constexpr float crossEndX = 800.0f;

	// the middle of the road along x, and of the one along z
	float GetRoadZ(float x);
	float GetCrossRoadX(float z);
	float GetRiverX(float z);

	float GetHeight(float x, float z);

	// of the corner of a region with the lowest x and z
	float GetCorner(int region);

	TerrainTileData CreateTile(int regionX, int regionZ);
}
