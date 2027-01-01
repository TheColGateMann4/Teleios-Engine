#pragma once
#include "Terrain/TerrainTileData.h"

#include <memory>

// a tile of terrain. The position of the entity is the corner of the tile with the lowest x and z, its rotation and scale
// are ignored, also those of its parents. Neighbors need the same size and number of samples, otherwise cracks show.
// Drawn into the G-buffer and the shadow maps, not into render textures. Add it with Scene::AddTerrain
struct TerrainComponent
{
	// runtime data, constant. Another tile replaces the drawn one
	std::shared_ptr<const TerrainTileData> tile;
};
