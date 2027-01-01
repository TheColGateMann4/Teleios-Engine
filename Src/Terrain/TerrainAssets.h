#pragma once
#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsShape.h"
#include "Terrain/TerrainTileData.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

// imported tiles and colliders, shared while someone holds them. Neither needs a GPU
namespace TerrainAssets
{
	// where a shared tile came from
	struct Origin
	{
		std::string path; // of the source
		AssetId id;
	};

	// a collider of its own for a tile, safe on worker threads. Throws if the tile is not valid
	std::shared_ptr<const PhysicsHeightFieldShape> BuildShape(const TerrainTileData& tile);

	// the tile of a source path or an id. Main thread only. A held tile stays as it is, there is no hot reload
	std::shared_ptr<const TerrainTileData> GetShared(const AssetLibrary& library, AssetId id);
	std::shared_ptr<const TerrainTileData> GetShared(std::string_view path); // from the shared library

	// the collider of such a tile, the same object for all who ask while one of them holds it. Main thread only
	std::shared_ptr<const PhysicsHeightFieldShape> GetSharedShape(const AssetLibrary& library, AssetId id);
	std::shared_ptr<const PhysicsHeightFieldShape> GetSharedShape(std::string_view path);

	// the collider of any tile, the same for all who ask while one of them holds it and the tile is not changed.
	// That of an imported tile is the shape of its asset. Main thread only
	std::shared_ptr<const PhysicsHeightFieldShape> GetSharedShape(const std::shared_ptr<const TerrainTileData>& tile);

	// the collider of GetSharedShape if it is there already, nullptr otherwise. Main thread only
	std::shared_ptr<const PhysicsHeightFieldShape> FindSharedShape(const std::shared_ptr<const TerrainTileData>& tile);

	// empty for a tile which was not returned by GetShared. Main thread only
	std::optional<Origin> FindOrigin(const TerrainTileData& tile);

	// for tiles and shapes which were made elsewhere, such as in a job: shares them as GetShared and GetSharedShape
	// would, and returns what is shared now, which is an older one if there is one. Main thread only
	std::shared_ptr<const TerrainTileData> Share(const AssetLibrary& library, AssetId id, std::shared_ptr<const TerrainTileData> tile);
	std::shared_ptr<const PhysicsHeightFieldShape> ShareShape(const std::shared_ptr<const TerrainTileData>& tile,
		std::shared_ptr<const PhysicsHeightFieldShape> shape);

	// whether the shape is the surface of the tile: same samples, size, heights and holes
	bool IsShapeOf(const PhysicsHeightFieldShape& shape, const TerrainTileData& tile);
}
