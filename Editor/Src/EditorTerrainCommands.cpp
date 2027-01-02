#include "EditorTerrainCommands.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/Components/PaintedFoliageComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainEditing.h"

#include <algorithm>
#include <cstring>

namespace
{
	void WriteCount(std::vector<std::uint8_t>& target, size_t count)
	{
		for (; count >= 128; count >>= 7)
			target.push_back(static_cast<std::uint8_t>(count | 128));

		target.push_back(static_cast<std::uint8_t>(count));
	}

	size_t ReadCount(std::span<const std::uint8_t> packed, size_t& position)
	{
		size_t count = 0;

		for (int shift = 0; position < packed.size(); shift += 7)
		{
			const std::uint8_t byte = packed[position++];
			count |= static_cast<size_t>(byte & 127) << shift;

			if ((byte & 128) == 0)
				break;
		}

		return count;
	}

	// the smallest rectangle of a grid of 'side' places per side outside of which 'isSame' holds for all
	template<class Same>
	GridRect FindChanged(std::uint32_t side, const Same& isSame)
	{
		std::uint32_t lowX = side, lowZ = side, highX = 0, highZ = 0;

		for (std::uint32_t z = 0; z < side; z++)
			for (std::uint32_t x = 0; x < side; x++)
				if (!isSame(x, z))
				{
					lowX = (std::min)(lowX, x);
					lowZ = (std::min)(lowZ, z);
					highX = (std::max)(highX, x);
					highZ = (std::max)(highZ, z);
				}

		if (lowX == side)
			return {};

		return { lowX, lowZ, highX - lowX + 1, highZ - lowZ + 1 };
	}

	void SetPaint(Scene& scene, Entity entity, const std::shared_ptr<const PaintedFoliage>& paint)
	{
		Registry& registry = scene.GetRegistry();

		if (paint == nullptr)
		{
			if (registry.Has<PaintedFoliageComponent>(entity))
				registry.Remove<PaintedFoliageComponent>(entity);
		}
		else if (PaintedFoliageComponent* component = registry.TryGet<PaintedFoliageComponent>(entity))
			component->paint = paint;
		else
			registry.Add<PaintedFoliageComponent>(entity).paint = paint;
	}
}

std::vector<std::uint8_t> EditorTerrainDelta::Pack(std::span<const std::uint8_t> values)
{
	std::vector<std::uint8_t> result;

	for (size_t i = 0; i < values.size();)
	{
		size_t zeros = i;

		while (zeros < values.size() && values[zeros] == 0)
			zeros++;

		// a run of zeros ends the values which are kept as they are, short ones are kept with them
		size_t end = zeros;

		while (end < values.size() && !(values[end] == 0 && end + 3 <= values.size() && values[end + 1] == 0 && values[end + 2] == 0))
			end++;

		WriteCount(result, zeros - i);
		WriteCount(result, end - zeros);
		result.insert(result.end(), values.begin() + static_cast<std::ptrdiff_t>(zeros), values.begin() + static_cast<std::ptrdiff_t>(end));
		i = end;
	}

	return result;
}

std::vector<std::uint8_t> EditorTerrainDelta::Unpack(std::span<const std::uint8_t> packed, size_t size)
{
	std::vector<std::uint8_t> result(size, 0);
	size_t position = 0;
	size_t target = 0;

	while (position < packed.size())
	{
		target += ReadCount(packed, position);
		const size_t count = ReadCount(packed, position);

		THROW_INTERNAL_ERROR_IF("A change of terrain is damaged", target + count > size || position + count > packed.size());

		std::copy_n(packed.begin() + static_cast<std::ptrdiff_t>(position), count, result.begin() + static_cast<std::ptrdiff_t>(target));
		position += count;
		target += count;
	}

	return result;
}

EditorTerrainDelta::EditorTerrainDelta(const TerrainTileData& before, const TerrainTileData& after)
	:
	m_layerCount(static_cast<std::uint32_t>(after.layers.size()))
{
	THROW_INTERNAL_ERROR_IF("Tiles of a stroke don't fit each other", before.heights.size() != after.heights.size()
		|| before.weights.size() != after.weights.size() || before.holes.size() != after.holes.size());

	if (before.heights != after.heights)
	{
		const std::uint32_t side = after.heightSamples;

		m_heights.rect = FindChanged(side, [&](std::uint32_t x, std::uint32_t z) { return before.heights[size_t{ z } * side + x] == after.heights[size_t{ z } * side + x]; });

		const GridRect& rect = m_heights.rect;
		const size_t area = size_t{ rect.width } * rect.depth;
		std::vector<std::uint8_t> values(area * 2);

		for (std::uint32_t z = 0; z < rect.depth; z++)
			for (std::uint32_t x = 0; x < rect.width; x++)
			{
				const size_t sample = size_t{ rect.z + z } * side + rect.x + x;
				const std::uint16_t difference = static_cast<std::uint16_t>(before.heights[sample] ^ after.heights[sample]);

				values[size_t{ z } * rect.width + x] = static_cast<std::uint8_t>(difference);
				values[area + size_t{ z } * rect.width + x] = static_cast<std::uint8_t>(difference >> 8);
			}

		m_heights.packed = Pack(values);
	}

	if (before.weights != after.weights)
	{
		const std::uint32_t side = after.weightResolution;
		const size_t layerArea = size_t{ side } * side;

		m_weights.rect = FindChanged(side, [&](std::uint32_t x, std::uint32_t z)
			{
				for (std::uint32_t layer = 0; layer < m_layerCount; layer++)
					if (before.weights[layer * layerArea + size_t{ z } * side + x] != after.weights[layer * layerArea + size_t{ z } * side + x])
						return false;

				return true;
			});

		const GridRect& rect = m_weights.rect;
		std::vector<std::uint8_t> values;
		values.reserve(size_t{ rect.width } * rect.depth * m_layerCount);

		for (std::uint32_t layer = 0; layer < m_layerCount; layer++)
			for (std::uint32_t z = rect.z; z < rect.z + rect.depth; z++)
				for (std::uint32_t x = rect.x; x < rect.x + rect.width; x++)
					values.push_back(static_cast<std::uint8_t>(before.weights[layer * layerArea + size_t{ z } * side + x] ^ after.weights[layer * layerArea + size_t{ z } * side + x]));

		m_weights.packed = Pack(values);
	}

	if (before.holes != after.holes)
	{
		m_holes.rect = FindChanged(after.GetCellCount(), [&](std::uint32_t x, std::uint32_t z) { return before.IsHoleCell(x, z) == after.IsHoleCell(x, z); });

		const GridRect& rect = m_holes.rect;
		std::vector<std::uint8_t> values;

		for (std::uint32_t z = rect.z; z < rect.z + rect.depth; z++)
			for (std::uint32_t x = rect.x; x < rect.x + rect.width; x++)
				values.push_back(before.IsHoleCell(x, z) != after.IsHoleCell(x, z));

		m_holes.packed = Pack(values);
	}
}

bool EditorTerrainDelta::IsEmpty() const
{
	return m_heights.rect.IsEmpty() && m_weights.rect.IsEmpty() && m_holes.rect.IsEmpty();
}

size_t EditorTerrainDelta::GetSize() const
{
	return sizeof(*this) + m_heights.packed.size() + m_weights.packed.size() + m_holes.packed.size();
}

void EditorTerrainDelta::Apply(Scene& scene, Entity entity) const
{
	const auto getTile = [&]() -> const TerrainTileData& { return *scene.GetRegistry().Get<TerrainComponent>(entity).tile; };

	if (!m_heights.rect.IsEmpty())
	{
		const GridRect& rect = m_heights.rect;
		const size_t area = size_t{ rect.width } * rect.depth;
		const std::vector<std::uint8_t> difference = Unpack(m_heights.packed, area * 2);
		const TerrainTileData& tile = getTile();
		std::vector<std::uint16_t> values(area);

		for (std::uint32_t z = 0; z < rect.depth; z++)
			for (std::uint32_t x = 0; x < rect.width; x++)
			{
				const size_t index = size_t{ z } * rect.width + x;

				values[index] = static_cast<std::uint16_t>(tile.heights[size_t{ rect.z + z } * tile.heightSamples + rect.x + x]
					^ (difference[index] | (difference[area + index] << 8)));
			}

		TerrainEditing::SetStoredHeights(scene, entity, rect, values);
	}

	if (!m_weights.rect.IsEmpty())
	{
		const GridRect& rect = m_weights.rect;
		std::vector<std::uint8_t> values = Unpack(m_weights.packed, size_t{ rect.width } * rect.depth * m_layerCount);
		const TerrainTileData& tile = getTile();
		const size_t layerArea = size_t{ tile.weightResolution } * tile.weightResolution;
		size_t index = 0;

		for (std::uint32_t layer = 0; layer < m_layerCount; layer++)
			for (std::uint32_t z = rect.z; z < rect.z + rect.depth; z++)
				for (std::uint32_t x = rect.x; x < rect.x + rect.width; x++)
					{
					values[index] = static_cast<std::uint8_t>(values[index] ^ tile.weights[layer * layerArea + size_t{ z } * tile.weightResolution + x]);
					index++;
				}

		TerrainEditing::SetWeights(scene, entity, rect, values);
	}

	if (!m_holes.rect.IsEmpty())
	{
		const GridRect& rect = m_holes.rect;
		std::vector<std::uint8_t> values = Unpack(m_holes.packed, size_t{ rect.width } * rect.depth);
		const TerrainTileData& tile = getTile();
		size_t index = 0;

		for (std::uint32_t z = rect.z; z < rect.z + rect.depth; z++)
			for (std::uint32_t x = rect.x; x < rect.x + rect.width; x++, index++)
				values[index] = static_cast<std::uint8_t>(values[index] ^ static_cast<int>(tile.IsHoleCell(x, z)));

		TerrainEditing::SetHoles(scene, entity, rect, values);
	}
}

EditorStrokeCommand::EditorStrokeCommand(std::vector<Tile> tiles, std::vector<Move> moves)
	:
	m_tiles(std::move(tiles)),
	m_moves(std::move(moves))
{

}

bool EditorStrokeCommand::Do(EditorContext& context)
{
	// the brush did it before the command was made
	if (!m_isDone)
		Apply(context, false);

	m_isDone = true;

	return true;
}

void EditorStrokeCommand::Undo(EditorContext& context)
{
	Apply(context, true);
	m_isDone = false;
}

void EditorStrokeCommand::Apply(EditorContext& context, bool isUndo)
{
	for (const Tile& tile : m_tiles)
	{
		const Entity entity = context.find(tile.id);

		if (entity.IsNull() || !context.scene.GetRegistry().Has<TerrainComponent>(entity))
			continue;

		if (isUndo && tile.original != nullptr)
			TerrainEditing::SetTile(context.scene, entity, tile.original);
		else if (!tile.delta.IsEmpty())
			tile.delta.Apply(context.scene, entity);

		if (tile.paintBefore != tile.paintAfter)
			SetPaint(context.scene, entity, isUndo ? tile.paintBefore : tile.paintAfter);
	}

	for (const Move& move : m_moves)
		if (const Entity entity = context.find(move.id); !entity.IsNull())
			context.scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(isUndo ? move.before : move.after);

	context.scene.MoveBodiesToEntities();
	TerrainEditing::ApplyChanges(context.scene);
}

size_t EditorStrokeCommand::GetSize() const
{
	size_t size = sizeof(*this) + m_moves.size() * sizeof(Move);

	for (const Tile& tile : m_tiles)
	{
		size += sizeof(Tile) + tile.delta.GetSize();

		if (tile.original != nullptr)
			size += tile.original->GetMemorySize();

		// the maps which this step replaced, the new ones are held by the scene or the next step
		if (tile.paintBefore != tile.paintAfter && tile.paintBefore != nullptr && tile.paintAfter != nullptr)
			for (size_t i = 0; i < tile.paintBefore->entries.size() && i < tile.paintAfter->entries.size(); i++)
				if (tile.paintBefore->entries[i].density != tile.paintAfter->entries[i].density && tile.paintBefore->entries[i].density != nullptr)
					size += tile.paintBefore->entries[i].density->size();
	}

	return size;
}

EditorTerrainCommand::EditorTerrainCommand(std::vector<Change> changes)
	:
	m_changes(std::move(changes))
{

}

bool EditorTerrainCommand::Do(EditorContext& context)
{
	Apply(context, false);

	return !m_changes.empty();
}

void EditorTerrainCommand::Undo(EditorContext& context)
{
	Apply(context, true);
}

void EditorTerrainCommand::Apply(EditorContext& context, bool isUndo)
{
	for (const Change& change : m_changes)
	{
		const Entity entity = context.find(change.id);

		if (entity.IsNull() || !context.scene.GetRegistry().Has<TerrainComponent>(entity))
			continue;

		if (change.tileAfter != nullptr)
			TerrainEditing::SetTile(context.scene, entity, isUndo ? change.tileBefore : change.tileAfter);

		if (change.changesPaint)
			SetPaint(context.scene, entity, isUndo ? change.paintBefore : change.paintAfter);
	}

	TerrainEditing::ApplyChanges(context.scene);
}

size_t EditorTerrainCommand::GetSize() const
{
	size_t size = sizeof(*this);

	for (const Change& change : m_changes)
	{
		size += sizeof(Change);

		if (change.tileBefore != nullptr)
			size += change.tileBefore->GetMemorySize();

		if (change.paintBefore != nullptr)
			size += change.paintBefore->GetMemorySize();
	}

	return size;
}
