#pragma once
#include "Physics/PhysicsShape.h"
#include "Terrain/TerrainTileData.h"

#include <memory>

// a tile of terrain. The position of the entity is the corner of the tile with the lowest x and z, its rotation and scale
// are ignored, also those of its parents. Neighbors need the same size and number of samples, otherwise cracks show.
// Drawn into the G-buffer and the shadow maps, not into render textures. Add it with Scene::AddTerrain.
// Change the ground with TerrainEditing
struct TerrainComponent
{
	// saved data. Another tile replaces the drawn one
	std::shared_ptr<const TerrainTileData> tile;

	// runtime data of TerrainEditing
	std::shared_ptr<TerrainTileData> editable; // the copy of this entity, which 'tile' points at once it was changed
	std::shared_ptr<PhysicsHeightFieldShape> collider; // of the body of this entity, which follows the changes
	std::uint64_t colliderRevision = 0; // of the tile, which the collider has
};
