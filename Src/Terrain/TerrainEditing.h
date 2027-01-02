#pragma once
#include "Ecs/Entity.h"
#include "System/GridChanges.h"

#include <DirectXMath.h>

#include <cstdint>
#include <memory>
#include <span>

class Scene;
struct TerrainTileData;

// a round brush on the ground, which works on all tiles that it touches
struct TerrainBrush
{
	DirectX::XMFLOAT2 position = {}; // X and Z of the world
	float radius = 5.0f; // metres
	float softness = 0.5f; // outer part of the radius over which the effect fades out, 0 to 1
};

// changes terrain while the game or a server runs. No Graphics, main thread only.
//
// The first change gives the entity a copy of its tile, so tiles of assets and those which others hold never change.
// Queries (TerrainQueries) and drawing follow at once. The collider of the entity follows with ApplyChanges, which the
// applications call before every fixed step. It is a body of the entity whose shape is the height field of the tile
// (TerrainAssets::BuildShape or GetSharedShape), another shape is left as it is.
//
// Heights are clamped to the range of each tile. The brushes keep the samples which neighbouring tiles share equal, also
// where four tiles meet; tiles with different ranges agree within a step of the coarser one and are clamped to what all
// of them can hold. Tiles with TerrainLockedComponent are left as they are. Neighbours need the same size and number of samples. Functions which throw change nothing
namespace TerrainEditing
{
	// of the tile of one entity, row after row along X. Heights are those of the tile, without the position of the entity.
	// These don't look at neighbours, see TerrainEdges
	void SetHeights(Scene& scene, Entity entity, const GridRect& samples, std::span<const float> heights);
	// weights of all layers of the texels, layer after layer. They are normalized
	void SetWeights(Scene& scene, Entity entity, const GridRect& texels, std::span<const std::uint8_t> weights);
	// one value for each cell of the grid, anything but 0 is a hole
	void SetHoles(Scene& scene, Entity entity, const GridRect& cells, std::span<const std::uint8_t> holes);

	// as SetHeights with the stored values, which an undo brings back exactly
	void SetStoredHeights(Scene& scene, Entity entity, const GridRect& samples, std::span<const std::uint16_t> heights);
	// another tile of the same size, number of samples and heights, such as with other layers. A body which has the
	// ground of the old one follows. The tile is shared, the next change copies it
	void SetTile(Scene& scene, Entity entity, std::shared_ptr<const TerrainTileData> tile);

	// 1 in the middle of the brush, 0 from the radius on. x and z of the world
	float GetBrushWeight(const TerrainBrush& brush, float x, float z);

	// brushes. Each returns the number of samples, texels or cells of all tiles which it changed
	size_t Raise(Scene& scene, const TerrainBrush& brush, float metres); // negative lowers, at the middle of the brush
	// towards a height of the world. Strength 1 sets it where the brush is full
	size_t Flatten(Scene& scene, const TerrainBrush& brush, float height, float strength);
	// towards the average of the neighbouring samples, strength 0 to 1
	size_t Smooth(Scene& scene, const TerrainBrush& brush, float strength);
	// more of a layer and less of the others, strength 0 to 1. Tiles with fewer layers are left as they are
	size_t Paint(Scene& scene, const TerrainBrush& brush, std::uint32_t layer, float strength);
	// holes, or ground again, in the cells whose middle is within the radius
	size_t SetHole(Scene& scene, const TerrainBrush& brush, bool isHole);

	// colliders take the changes since the last call. Several changes cost like one
	void ApplyChanges(Scene& scene);
}
