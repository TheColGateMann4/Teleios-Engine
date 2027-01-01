#pragma once
#include "Assets/AssetList.h"
#include "Terrain/TerrainTileData.h"

#include <cstdint>
#include <filesystem>
#include <vector>

// tiles of terrain from a 16 bit greyscale picture of heights. The value 0 is the lowest height, 65535 the top of the range.
// The picture is seen from above: its columns go in +X, its lowest row is at z = 0
namespace TerrainImport
{
	struct Options
	{
		float size = TerrainTileData::defaultSize; // of one tile in metres
		std::uint32_t heightSamples = TerrainTileData::defaultHeightSamples; // per side of a tile
		float lowestHeight = 0.0f;
		float heightRange = 100.0f;
		std::uint32_t tilesX = 1;
		std::uint32_t tilesZ = 1;
		std::uint32_t weightResolution = TerrainTileData::defaultWeightResolution;

		// of a RAW file, 0 for a square one
		std::uint32_t rawWidth = 0;
		std::uint32_t rawHeight = 0;
	};

	// from "size", "samples", "lowest", "range", "tilesx", "tilesz", "weights", "width" and "height". Throws for others
	Options GetOptions(const AssetSettings& settings);

	// tiles row after row, tile (x, z) has the index z * tilesX + x and its corner at (x * size, 0, z * size).
	// The picture is a PNG or TIFF with one 16 bit channel, or little endian 16 bit values without a header (.raw, .r16).
	// Heights are taken as they are if the picture has tiles * (samples - 1) + 1 pixels per side, otherwise it is
	// resampled. Neighbouring tiles have equal edges
	std::vector<TerrainTileData> MakeTiles(const std::filesystem::path& picture, const Options& options);

	// writes them as <name of the picture>_<x>_<z>.terrain into the folder, existing files are replaced.
	// Returns the files in the order of the tiles
	std::vector<std::filesystem::path> WriteTiles(const std::filesystem::path& picture, const std::filesystem::path& folder, const Options& options);
}
