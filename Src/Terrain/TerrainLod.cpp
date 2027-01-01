#include "TerrainLod.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace
{
	// of the range of a level, where the move begins at the earliest
	constexpr float morphStartPart = 0.7f;
	// of rounding
	constexpr float margin = 0.01f;
	// of a square with sides of 1
	constexpr float diagonal = 1.41421356f;

	// samples on the far edge take the corner of the tile itself, so that neighbors get exactly the same value
	float GetCoordinate(float corner, float size, float cellSize, std::uint32_t sample, std::uint32_t cells)
	{
		return sample == cells ? corner + size : corner + static_cast<float>(sample) * cellSize;
	}
}

std::uint32_t TerrainLod::GetGridCells(std::uint32_t tileCells, std::uint32_t maximum)
{
	return std::min(tileCells, maximum);
}

std::uint32_t TerrainLod::GetLevelCount(std::uint32_t tileCells, std::uint32_t gridCells)
{
	return static_cast<std::uint32_t>(std::bit_width(tileCells / gridCells));
}

TerrainLod::NodeHeights::NodeHeights(const TerrainTileData& tile, std::uint32_t gridCells)
	:
	m_gridCells(gridCells),
	m_cells(tile.GetCellCount())
{
	THROW_INTERNAL_ERROR_IF("Terrain nodes need 2^k cells, at least 2 and at most those of the tile",
		gridCells < 2 || gridCells > m_cells || !std::has_single_bit(gridCells));

	m_levels.resize(TerrainLod::GetLevelCount(m_cells, gridCells));

	for (size_t level = 0; level < m_levels.size(); level++)
	{
		const std::uint32_t count = (m_cells / gridCells) >> level;

		m_levels[level].resize(size_t{ count } * count);
		Calculate(tile, level, 0, 0, count - 1, count - 1);
	}
}

void TerrainLod::NodeHeights::Update(const TerrainTileData& tile, const GridRect& changed)
{
	THROW_INTERNAL_ERROR_IF("Terrain nodes belong to another tile", tile.GetCellCount() != m_cells);
	THROW_INTERNAL_ERROR_IF("Changed part of a terrain tile is outside of it",
		changed.IsEmpty() || changed.x + changed.width > tile.heightSamples || changed.z + changed.depth > tile.heightSamples);

	const std::uint32_t count = m_cells / m_gridCells;

	// a sample on an edge belongs to the nodes on both sides
	std::uint32_t firstX = (changed.x - std::min(changed.x, 1u)) / m_gridCells;
	std::uint32_t firstZ = (changed.z - std::min(changed.z, 1u)) / m_gridCells;
	std::uint32_t lastX = std::min((changed.x + changed.width - 1) / m_gridCells, count - 1);
	std::uint32_t lastZ = std::min((changed.z + changed.depth - 1) / m_gridCells, count - 1);

	for (size_t level = 0; level < m_levels.size(); level++)
	{
		Calculate(tile, level, firstX, firstZ, lastX, lastZ);

		firstX /= 2;
		firstZ /= 2;
		lastX /= 2;
		lastZ /= 2;
	}
}

void TerrainLod::NodeHeights::Calculate(const TerrainTileData& tile, size_t level, std::uint32_t firstX, std::uint32_t firstZ,
	std::uint32_t lastX, std::uint32_t lastZ)
{
	const std::uint32_t count = (m_cells / m_gridCells) >> level;

	for (std::uint32_t nodeZ = firstZ; nodeZ <= lastZ; nodeZ++)
		for (std::uint32_t nodeX = firstX; nodeX <= lastX; nodeX++)
		{
			HeightBounds bounds;

			// the leaves from the samples, which include those on the shared edges
			if (level == 0)
			{
				std::uint16_t lowest = TerrainTileData::maxStoredHeight;
				std::uint16_t highest = 0;

				for (std::uint32_t z = nodeZ * m_gridCells; z <= (nodeZ + 1) * m_gridCells; z++)
					for (std::uint32_t x = nodeX * m_gridCells; x <= (nodeX + 1) * m_gridCells; x++)
					{
						const std::uint16_t height = tile.heights[size_t{ z } * tile.heightSamples + x];
						lowest = std::min(lowest, height);
						highest = std::max(highest, height);
					}

				const float scale = tile.heightRange / TerrainTileData::maxStoredHeight;

				bounds = { tile.lowestHeight + lowest * scale, tile.lowestHeight + highest * scale };
			}
			else
			{
				bounds = Get(static_cast<std::uint32_t>(level - 1), 2 * nodeX, 2 * nodeZ);

				for (std::uint32_t child = 1; child < 4; child++)
				{
					const HeightBounds& other = Get(static_cast<std::uint32_t>(level - 1), 2 * nodeX + (child & 1), 2 * nodeZ + (child >> 1));
					bounds.lowest = std::min(bounds.lowest, other.lowest);
					bounds.highest = std::max(bounds.highest, other.highest);
				}
			}

			m_levels[level][size_t{ nodeZ } * count + nodeX] = bounds;
		}
}

const TerrainLod::HeightBounds& TerrainLod::NodeHeights::Get(std::uint32_t level, std::uint32_t x, std::uint32_t z) const
{
	const std::uint32_t count = (m_cells / m_gridCells) >> level;

	return m_levels.at(level).at(size_t{ z } * count + x);
}

std::uint32_t TerrainLod::NodeHeights::GetLevelCount() const
{
	return static_cast<std::uint32_t>(m_levels.size());
}

std::uint32_t TerrainLod::NodeHeights::GetGridCells() const
{
	return m_gridCells;
}

TerrainLod::Ranges TerrainLod::MakeRanges(float leafSize, float levelDistance)
{
	const float distance = std::max(levelDistance, minLevelDistance);
	Ranges ranges;

	for (std::uint32_t level = 0; level < maxLevels; level++)
	{
		const float nodeSize = leafSize * static_cast<float>(1u << level);

		ranges.split[level] = distance * nodeSize;
		// completely moved before a node of the level above can begin
		ranges.morphEnd[level] = ranges.split[level] * (1.0f - margin);
		ranges.morphStart[level] = ranges.morphEnd[level] * morphStartPart;

		// not moved yet on edges to the level below: those are closer than the range below and one node of this level
		if (level > 0)
			ranges.morphStart[level] = std::max(ranges.morphStart[level],
				(ranges.split[level - 1] + nodeSize * diagonal) * (1.0f + margin));
	}

	return ranges;
}

std::vector<std::uint16_t> TerrainLod::MakeGridIndices()
{
	// block by block, so that shaded vertices are used again
	constexpr std::uint32_t blockWidth = 8;

	std::vector<std::uint16_t> indices;
	indices.reserve(size_t{ maxGridCells } * maxGridCells * 6);

	const auto vertex = [](std::uint32_t x, std::uint32_t z)
		{
			return static_cast<std::uint16_t>(z * (maxGridCells + 1) + x);
		};

	for (std::uint32_t block = 0; block < maxGridCells; block += blockWidth)
		for (std::uint32_t z = 0; z < maxGridCells; z++)
			for (std::uint32_t x = block; x < block + blockWidth; x++)
			{
				indices.insert(indices.end(), { vertex(x, z), vertex(x + 1, z + 1), vertex(x + 1, z) });
				indices.insert(indices.end(), { vertex(x, z), vertex(x, z + 1), vertex(x + 1, z + 1) });
			}

	return indices;
}

float TerrainLod::GetMorph(const Ranges& ranges, std::uint32_t level, std::uint32_t levelCount, float distance)
{
	if (level + 1 >= levelCount)
		return 0.0f;

	const float inverse = 1.0f / (ranges.morphEnd[level] - ranges.morphStart[level]);

	return std::clamp((distance - ranges.morphStart[level]) * inverse, 0.0f, 1.0f);
}

float TerrainLod::GetVerticalDistance(float eyeHeight, float lowest, float highest)
{
	return std::max({ lowest - eyeHeight, eyeHeight - highest, 0.0f });
}

float TerrainLod::GetDistance(DirectX::XMFLOAT3 eye, float x, float z, float verticalDistance)
{
	const float dx = x - eye.x;
	const float dz = z - eye.z;

	return std::sqrt(dx * dx + dz * dz + verticalDistance * verticalDistance);
}

BoundingBox TerrainLod::GetNodeBox(const NodeHeights& heights, DirectX::XMFLOAT3 position, float size, const Node& node)
{
	const std::uint32_t nodeCells = heights.GetGridCells() << node.level;
	const std::uint32_t cells = heights.GetGridCells() << (heights.GetLevelCount() - 1);
	const float cellSize = size / static_cast<float>(cells);
	const HeightBounds& bounds = heights.Get(node.level, node.x / nodeCells, node.z / nodeCells);

	return BoundingBox(
		{ GetCoordinate(position.x, size, cellSize, node.x, cells), position.y + bounds.lowest, GetCoordinate(position.z, size, cellSize, node.z, cells) },
		{ GetCoordinate(position.x, size, cellSize, node.x + nodeCells, cells), position.y + bounds.highest, GetCoordinate(position.z, size, cellSize, node.z + nodeCells, cells) });
}

void TerrainLod::Select(const NodeHeights& heights, DirectX::XMFLOAT3 position, float size, const Ranges& ranges, const View& view, std::vector<Node>& nodes)
{
	const auto add = [&](this const auto& self, std::uint32_t level, std::uint32_t x, std::uint32_t z) -> void
		{
			const std::uint32_t nodeCells = heights.GetGridCells() << level;
			const Node node = { x * nodeCells, z * nodeCells, level };
			const BoundingBox box = GetNodeBox(heights, position, size, node);

			if (view.frustum != nullptr && !view.frustum->HasInside(box))
				return;

			bool splits = false;

			if (level > 0 && view.uniformLevel >= 0)
				splits = level > static_cast<std::uint32_t>(view.uniformLevel);
			else if (level > 0)
			{
				const float nearestX = std::clamp(view.eye.x, box.min.x, box.max.x);
				const float nearestZ = std::clamp(view.eye.z, box.min.z, box.max.z);

				splits = GetDistance(view.eye, nearestX, nearestZ, view.verticalDistance) < ranges.split[level - 1];
			}

			if (!splits)
			{
				nodes.push_back(node);
				return;
			}

			for (std::uint32_t child = 0; child < 4; child++)
				self(level - 1, 2 * x + (child & 1), 2 * z + (child >> 1));
		};

	add(heights.GetLevelCount() - 1, 0, 0);
}

DirectX::XMFLOAT3 TerrainLod::GetVertexPosition(const TerrainTileData& tile, DirectX::XMFLOAT3 position, std::uint32_t gridCells,
	const Ranges& ranges, const View& view, const Node& node, std::uint32_t gridX, std::uint32_t gridZ)
{
	const std::uint32_t cells = tile.GetCellCount();
	const std::uint32_t stride = 1u << node.level;
	const float cellSize = tile.GetCellSize();

	const auto getSample = [&](std::uint32_t x, std::uint32_t z)
		{
			return DirectX::XMFLOAT3{
				GetCoordinate(position.x, tile.size, cellSize, x, cells),
				position.y + tile.GetSampleHeight(x, z),
				GetCoordinate(position.z, tile.size, cellSize, z, cells) };
		};

	const DirectX::XMFLOAT3 own = getSample(node.x + gridX * stride, node.z + gridZ * stride);

	if (view.uniformLevel >= 0)
		return own;

	const float morph = GetMorph(ranges, node.level, GetLevelCount(cells, gridCells), GetDistance(view.eye, own.x, own.z, view.verticalDistance));
	const DirectX::XMFLOAT3 target = getSample(node.x + (gridX & ~1u) * stride, node.z + (gridZ & ~1u) * stride);
	const float rest = 1.0f - morph;

	// not a lerp, so that both ends are exact
	return { own.x * rest + target.x * morph, own.y * rest + target.y * morph, own.z * rest + target.z * morph };
}
