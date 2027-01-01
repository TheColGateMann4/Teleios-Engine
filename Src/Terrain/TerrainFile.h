#pragma once
#include "Assets/AssetLibrary.h"
#include "Terrain/TerrainTileData.h"

#include <filesystem>
#include <span>
#include <string_view>

// .terrain files: one tile each. The small values and the layers are saved field by field, heights, weights and holes
// as blocks. The source is an AssetFile of type Terrain itself, which the importer checks and passes on
namespace TerrainFile
{
	// of the layout, raise it when the content changes
	constexpr std::uint32_t version = 1;

	// throws if the tile is not valid. The saved weights are normalized
	std::vector<std::byte> Write(const TerrainTileData& tile);

	// throws with the reason for data which is damaged
	TerrainTileData Read(std::span<const std::byte> content);

	// the file in the source tree. Written beside it and renamed
	void Save(const std::filesystem::path& path, const TerrainTileData& tile);

	// such a file, the errors name it
	TerrainTileData ReadSource(const std::filesystem::path& path);

	// the imported tile of a source path, from the shared library. Throws if it wasn't imported.
	// Safe on worker threads, TerrainAssets shares tiles
	TerrainTileData Load(std::string_view path);
}
