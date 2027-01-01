#include "TerrainAssets.h"
#include "Terrain/TerrainFile.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace
{
	struct TileEntry
	{
		std::weak_ptr<const TerrainTileData> tile;
		TerrainAssets::Origin origin;
	};

	struct ShapeEntry
	{
		std::weak_ptr<const TerrainTileData> tile;
		std::weak_ptr<const PhysicsHeightFieldShape> shape;
		std::uint64_t revision = 0; // of the tile
	};

	// by the imported file, as ids may repeat between libraries
	std::map<std::filesystem::path, TileEntry>& GetTiles()
	{
		static std::map<std::filesystem::path, TileEntry> tiles;

		return tiles;
	}

	std::map<const TerrainTileData*, ShapeEntry>& GetShapes()
	{
		static std::map<const TerrainTileData*, ShapeEntry> shapes;

		return shapes;
	}

	std::shared_ptr<const TerrainTileData> FindTile(const std::filesystem::path& file)
	{
		const auto found = GetTiles().find(file);

		return found == GetTiles().end() ? nullptr : found->second.tile.lock();
	}
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::BuildShape(const TerrainTileData& tile)
{
	tile.Validate();

	return std::make_shared<PhysicsHeightFieldShape>(tile.heightSamples, tile.size, tile.lowestHeight, tile.heightRange, tile.heights, tile.holes);
}

std::shared_ptr<const TerrainTileData> TerrainAssets::Share(const AssetLibrary& library, AssetId id, std::shared_ptr<const TerrainTileData> tile)
{
	std::erase_if(GetTiles(), [](const auto& entry) { return entry.second.tile.expired(); });

	const std::filesystem::path file = library.GetFilePath(id, AssetType::Terrain);

	if (std::shared_ptr<const TerrainTileData> existing = FindTile(file))
		return existing;

	const AssetInfo* info = library.GetInfo(id);

	GetTiles()[file] = { tile, { info != nullptr ? info->path : std::string(), id } };

	return tile;
}

std::shared_ptr<const TerrainTileData> TerrainAssets::GetShared(const AssetLibrary& library, AssetId id)
{
	if (std::shared_ptr<const TerrainTileData> existing = FindTile(library.GetFilePath(id, AssetType::Terrain)))
		return existing;

	return Share(library, id, std::make_shared<const TerrainTileData>(TerrainFile::Read(library.Load(id, AssetType::Terrain, TerrainFile::version))));
}

std::shared_ptr<const TerrainTileData> TerrainAssets::GetShared(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return GetShared(library, library.Require(path, AssetType::Terrain));
}

std::optional<TerrainAssets::Origin> TerrainAssets::FindOrigin(const TerrainTileData& tile)
{
	// a changed tile is a copy, so it is never found
	for (const auto& [file, entry] : GetTiles())
		if (entry.tile.lock().get() == &tile)
			return entry.origin;

	return std::nullopt;
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::ShareShape(const std::shared_ptr<const TerrainTileData>& tile,
	std::shared_ptr<const PhysicsHeightFieldShape> shape)
{
	std::erase_if(GetShapes(), [](const auto& entry) { return entry.second.shape.expired() || entry.second.tile.expired(); });

	ShapeEntry& entry = GetShapes()[tile.get()];
	const std::uint64_t revision = tile->changes.GetRevision();

	if (std::shared_ptr<const PhysicsHeightFieldShape> existing = entry.shape.lock(); existing && entry.tile.lock() == tile && entry.revision == revision)
		return existing;

	entry = { tile, shape, revision };

	return shape;
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::FindSharedShape(const std::shared_ptr<const TerrainTileData>& tile)
{
	const auto found = GetShapes().find(tile.get());

	if (found != GetShapes().end() && found->second.tile.lock() == tile && found->second.revision == tile->changes.GetRevision())
		return found->second.shape.lock();

	return nullptr;
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::GetSharedShape(const std::shared_ptr<const TerrainTileData>& tile)
{
	if (std::shared_ptr<const PhysicsHeightFieldShape> existing = FindSharedShape(tile))
		return existing;

	return ShareShape(tile, BuildShape(*tile));
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::GetSharedShape(const AssetLibrary& library, AssetId id)
{
	return GetSharedShape(GetShared(library, id));
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::GetSharedShape(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return GetSharedShape(library, library.Require(path, AssetType::Terrain));
}

bool TerrainAssets::IsShapeOf(const PhysicsHeightFieldShape& shape, const TerrainTileData& tile)
{
	if (shape.GetSamplesPerSide() != tile.heightSamples || shape.GetSize() != tile.size || shape.GetLowestHeight() != tile.lowestHeight
		|| shape.GetHeightRange() != tile.heightRange || shape.GetHeights() != tile.heights)
		return false;

	// a shape without holes may have no array of them
	return shape.GetHoles().empty() ? std::ranges::all_of(tile.holes, [](std::uint8_t bits) { return bits == 0; }) : shape.GetHoles() == tile.holes;
}
