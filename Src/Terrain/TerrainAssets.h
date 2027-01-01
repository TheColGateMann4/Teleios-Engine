#pragma once
#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsShape.h"
#include "Terrain/TerrainTileData.h"

#include <memory>
#include <string_view>

// imported tiles and their colliders, shared while someone holds them. Neither needs a GPU
namespace TerrainAssets
{
	// a collider of its own for a tile, safe on worker threads. Throws if the tile is not valid
	std::shared_ptr<const PhysicsHeightFieldShape> BuildShape(const TerrainTileData& tile);

	// the tile of a source path or an id. Main thread only. A held tile stays as it is, there is no hot reload
	std::shared_ptr<const TerrainTileData> GetShared(const AssetLibrary& library, AssetId id);
	std::shared_ptr<const TerrainTileData> GetShared(std::string_view path); // from the shared library

	// the collider of such a tile, the same object for all who ask while one of them holds it. Main thread only
	std::shared_ptr<const PhysicsHeightFieldShape> GetSharedShape(const AssetLibrary& library, AssetId id);
	std::shared_ptr<const PhysicsHeightFieldShape> GetSharedShape(std::string_view path);
}
