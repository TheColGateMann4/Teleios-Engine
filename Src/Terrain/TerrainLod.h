#pragma once
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Terrain/TerrainTileData.h"

#include <array>
#include <cstdint>
#include <vector>

// levels of detail of drawn terrain (CDLOD), without anything which needs a GPU.
//
// A tile is a quadtree over its cells. Every node is drawn as the same grid of cells, so a node of level L covers
// GetGridCells * 2^L cells of the tile and uses every 2^L th sample. A node splits when the eye is closer to it than the
// range of the level below. Towards the end of the range of its level every second vertex moves onto its neighbor with
// the lower index, which gives exactly the triangles of the level above. The move only depends on the distance of the vertex
// itself, so nodes and tiles which share an edge agree there and there are no cracks. That needs the same size and number
// of samples for neighbors
namespace TerrainLod
{
	constexpr std::uint32_t maxGridCells = 32; // has to match Terrain.hlsli
	constexpr std::uint32_t maxLevels = 12;

	// ranges below this break the morph
	constexpr float minLevelDistance = 3.3f;
	constexpr float defaultLevelDistance = 4.0f;

	// cells of one node per side
	std::uint32_t GetGridCells(std::uint32_t tileCells, std::uint32_t maximum = maxGridCells);
	std::uint32_t GetLevelCount(std::uint32_t tileCells, std::uint32_t gridCells);

	struct HeightBounds
	{
		float lowest = 0.0f; // in metres, as the tile gives heights
		float highest = 0.0f;
	};

	// lowest and highest height of every node
	class NodeHeights
	{
	public:
		NodeHeights() = default;
		NodeHeights(const TerrainTileData& tile, std::uint32_t gridCells);

	public:
		// after a change of the samples in 'changed' of the tile which this was made of
		void Update(const TerrainTileData& tile, const GridRect& changed);

		// x and z count nodes of the level
		const HeightBounds& Get(std::uint32_t level, std::uint32_t x, std::uint32_t z) const;

		std::uint32_t GetLevelCount() const;
		std::uint32_t GetGridCells() const;

	private:
		// of the nodes from (firstX, firstZ) to (lastX, lastZ) of a level, from the samples or the level below
		void Calculate(const TerrainTileData& tile, size_t level, std::uint32_t firstX, std::uint32_t firstZ, std::uint32_t lastX, std::uint32_t lastZ);

	private:
		std::uint32_t m_gridCells = 0;
		std::uint32_t m_cells = 0;
		std::vector<std::vector<HeightBounds>> m_levels;
	};

	struct Ranges
	{
		std::array<float, maxLevels> split = {}; // closer than split[L] a node of level L + 1 splits into level L
		std::array<float, maxLevels> morphStart = {};
		std::array<float, maxLevels> morphEnd = {};
	};

	// 'leafSize' is the size of a node of level 0 in metres, 'levelDistance' the range of level 0 in such sizes
	Ranges MakeRanges(float leafSize, float levelDistance);

	// how far the vertices of a level have moved to the level above, 0 to 1. The highest level of a tile never moves
	float GetMorph(const Ranges& ranges, std::uint32_t level, std::uint32_t levelCount, float distance);

	// from the eye to the slab in which all terrain lies, the same for all tiles
	float GetVerticalDistance(float eyeHeight, float lowest, float highest);

	// horizontal distance and the vertical one of GetVerticalDistance, never to the height of a single point
	float GetDistance(DirectX::XMFLOAT3 eye, float x, float z, float verticalDistance);

	struct Node
	{
		std::uint32_t x = 0; // first cell
		std::uint32_t z = 0;
		std::uint32_t level = 0;
	};

	// of the grid with maxGridCells cells per side which all nodes draw, vertices row after row along X. The cells are split
	// from the low corner to the high one and clockwise seen from above. A node with fewer cells clamps its vertices
	std::vector<std::uint16_t> MakeGridIndices();

	struct View
	{
		DirectX::XMFLOAT3 eye = {};
		float verticalDistance = 0.0f;
		const Frustum* frustum = nullptr; // null draws everything
		int uniformLevel = -1; // if not negative, all nodes have this level and nothing moves
	};

	// appends the nodes which the view draws. 'position' is the low corner of the tile, 'size' and 'cells' are those of the tile
	void Select(const NodeHeights& heights, DirectX::XMFLOAT3 position, float size, const Ranges& ranges, const View& view, std::vector<Node>& nodes);

	BoundingBox GetNodeBox(const NodeHeights& heights, DirectX::XMFLOAT3 position, float size, const Node& node);

	// of the vertex at (gridX, gridZ) of a node, as VS_Terrain.hlsl calculates it
	DirectX::XMFLOAT3 GetVertexPosition(const TerrainTileData& tile, DirectX::XMFLOAT3 position, std::uint32_t gridCells,
		const Ranges& ranges, const View& view, const Node& node, std::uint32_t gridX, std::uint32_t gridZ);
}
