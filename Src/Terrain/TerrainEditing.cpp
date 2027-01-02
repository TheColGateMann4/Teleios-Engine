#include "TerrainEditing.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TerrainLockedComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainAssets.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
	// where the corner of the tile is. The matrices of a new or moved entity may not be up to date
	DirectX::XMFLOAT3 GetTilePosition(const Scene& scene, Entity entity)
	{
		const Registry& registry = scene.GetRegistry();
		DirectX::XMMATRIX world = registry.Get<TransformComponent>(entity).CalculateLocalTransform();

		for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
			world = DirectX::XMMatrixMultiply(world, registry.Get<TransformComponent>(parent).CalculateLocalTransform());

		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, world.r[3]);

		return result;
	}

	TerrainComponent& GetTerrain(Scene& scene, Entity entity)
	{
		THROW_INTERNAL_ERROR_IF("The entity has no terrain", !scene.IsAlive(entity) || !scene.GetRegistry().Has<TerrainComponent>(entity));

		TerrainComponent& terrain = scene.GetRegistry().Get<TerrainComponent>(entity);

		THROW_INTERNAL_ERROR_IF("The terrain of the entity has no tile", terrain.tile == nullptr);

		return terrain;
	}

	// gives the body of the entity a shape of its own, if its shape is the ground of the tile. Before the tile is changed
	void LinkCollider(Scene& scene, Entity entity, TerrainComponent& terrain)
	{
		PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity);

		if (physics == nullptr)
			return;

		const PhysicsShape* current = physics->description.shape.get();

		if (current == terrain.collider.get() || current->GetType() != PhysicsShapeType::HeightField)
			return;

		const PhysicsHeightFieldShape& field = static_cast<const PhysicsHeightFieldShape&>(*current);

		// a collider of something else
		if (!TerrainAssets::IsShapeOf(field, *terrain.tile))
			return;

		const TerrainTileData& tile = *terrain.tile;

		// cooked and put into the body by ApplyChanges
		terrain.collider = std::make_shared<PhysicsHeightFieldShape>(tile.heightSamples, tile.size, tile.lowestHeight, tile.heightRange, tile.heights, tile.holes);
		terrain.colliderRevision = tile.changes.GetRevision();
		physics->description.shape = terrain.collider;
	}

	// the tile of the entity, which may be changed
	TerrainTileData& Edit(Scene& scene, Entity entity)
	{
		TerrainComponent& terrain = GetTerrain(scene, entity);

		// not the own copy anymore if another tile was given to the component
		if (terrain.editable != nullptr && terrain.editable == terrain.tile)
		{
			LinkCollider(scene, entity, terrain);
			return *terrain.editable;
		}

		// the shape of another tile, if the component was given one
		terrain.collider = nullptr;
		LinkCollider(scene, entity, terrain);

		terrain.editable = std::make_shared<TerrainTileData>(*terrain.tile);
		terrain.editable->changes = {};
		terrain.tile = terrain.editable;
		terrain.colliderRevision = 0;

		return *terrain.editable;
	}

	void CheckRect(const GridRect& rect, std::uint32_t side, size_t valueCount, size_t valuesPerElement)
	{
		THROW_INTERNAL_ERROR_IF("A changed part of a terrain tile is outside of it",
			rect.IsEmpty() || rect.x >= side || rect.z >= side || rect.width > side - rect.x || rect.depth > side - rect.z);
		THROW_INTERNAL_ERROR_IF("The number of values doesn't fit the changed part of the terrain tile",
			valueCount != size_t{ rect.width } * rect.depth * valuesPerElement);
	}

	void Record(TerrainTileData& tile, TerrainGrid grid, const GridRect& rect)
	{
		GridChangeLog<3>::Rects rects = {};
		rects[static_cast<size_t>(grid)] = rect;

		tile.changes.Add(rects);
	}

	void CheckBrush(const TerrainBrush& brush)
	{
		// every comparison is false for NaN
		THROW_INTERNAL_ERROR_IF("A terrain brush needs a finite position and a radius above 0",
			!(std::isfinite(brush.position.x) && std::isfinite(brush.position.y) && brush.radius > 0.0f && brush.radius <= TerrainTileData::maxSize));
		THROW_INTERNAL_ERROR_IF("The softness of a terrain brush is from 0 to 1", !(brush.softness >= 0.0f && brush.softness <= 1.0f));
	}

	// 1 in the middle, 0 from the radius on
	float GetWeight(const TerrainBrush& brush, float x, float z)
	{
		const float distance = std::hypot(x - brush.position.x, z - brush.position.y) / brush.radius;

		if (!(distance < 1.0f))
			return 0.0f;

		const float full = 1.0f - brush.softness;

		if (distance <= full)
			return 1.0f;

		const float t = (1.0f - distance) / brush.softness;

		return t * t * (3.0f - 2.0f * t);
	}

	struct Target
	{
		Entity entity;
		std::uint64_t id = 0;
		DirectX::XMFLOAT3 position = {};
		const TerrainTileData* tile = nullptr;
	};

	// tiles which reach into the square around the brush, grown by 'margin'. In the order of their ids, so that the same
	// scene always gives the same result
	std::vector<Target> FindTiles(Scene& scene, const TerrainBrush& brush, float margin)
	{
		std::vector<Target> targets;
		const float reach = brush.radius + margin;

		scene.GetRegistry().ForEach<TerrainComponent, IdComponent>([&](Entity entity, const TerrainComponent& terrain, const IdComponent& id)
			{
				if (!scene.IsAlive(entity) || terrain.tile == nullptr || scene.GetRegistry().Has<TerrainLockedComponent>(entity))
					return;

				const DirectX::XMFLOAT3 position = GetTilePosition(scene, entity);
				const float size = terrain.tile->size;

				if (position.x <= brush.position.x + reach && position.x + size >= brush.position.x - reach
					&& position.z <= brush.position.y + reach && position.z + size >= brush.position.y - reach)
					targets.push_back({ entity, id.id, position, terrain.tile.get() });
			});

		std::ranges::sort(targets, {}, &Target::id);

		return targets;
	}

	// indices from 'first' to 'last' of a grid with 'count' places, whose place is 'offset' + index * 'spacing' from the
	// corner and within 'reach' of 'center'. False if there is none
	bool GetRange(double corner, double offset, double spacing, std::uint32_t count, double center, double reach, std::uint32_t& first, std::uint32_t& last)
	{
		const double low = std::ceil((center - reach - corner - offset) / spacing);
		const double high = std::floor((center + reach - corner - offset) / spacing);

		if (high < 0.0 || low > static_cast<double>(count - 1) || high < low)
			return false;

		first = static_cast<std::uint32_t>((std::max)(low, 0.0));
		last = static_cast<std::uint32_t>((std::min)(high, static_cast<double>(count - 1)));

		return true;
	}

	// tiles whose samples lie on one lattice, so that those at the same place are one point of the ground
	struct Lattice
	{
		float cellSize = 0.0f;
		float size = 0.0f;
		double originX = 0.0; // of the point (0, 0)
		double originZ = 0.0;
		std::vector<size_t> targets;
	};

	std::vector<Lattice> MakeLattices(const std::vector<Target>& targets)
	{
		std::vector<Lattice> lattices;

		for (size_t i = 0; i < targets.size(); i++)
		{
			const TerrainTileData& tile = *targets[i].tile;
			const float cellSize = tile.GetCellSize();

			const auto fits = [&](const Lattice& lattice)
				{
					const double x = (targets[i].position.x - lattice.originX) / cellSize;
					const double z = (targets[i].position.z - lattice.originZ) / cellSize;

					return lattice.cellSize == cellSize && lattice.size == tile.size
						&& std::abs(x - std::round(x)) < 0.05 && std::abs(z - std::round(z)) < 0.05;
				};

			const auto found = std::ranges::find_if(lattices, fits);

			if (found != lattices.end())
				found->targets.push_back(i);
			else
				lattices.push_back({ cellSize, tile.size, targets[i].position.x, targets[i].position.z, { i } });
		}

		return lattices;
	}

	// gives every point of the ground under the brush one new height, and writes it into all tiles which have the point.
	// 'change' gets the height of the world, the weight of the brush and the average of the eight neighbours
	template<class Change>
	size_t ChangeHeights(Scene& scene, const TerrainBrush& brush, bool usesNeighbors, const Change& change)
	{
		struct Point
		{
			float height = 0.0f; // of the world
			float lowest = -std::numeric_limits<float>::max(); // what all tiles of the point can hold
			float highest = std::numeric_limits<float>::max();
			float result = 0.0f;
			bool exists = false;
			bool isChanged = false;
		};

		std::vector<Target> targets = FindTiles(scene, brush, 0.0f);
		size_t count = 0;

		// neighbours for the average may lie in tiles which the brush itself does not reach
		if (usesNeighbors && !targets.empty())
			targets = FindTiles(scene, brush, 2.0f * targets.front().tile->GetCellSize());

		for (const Lattice& lattice : MakeLattices(targets))
		{
			const double cellSize = lattice.cellSize;

			// the points of the square around the brush, with a border for the average
			const std::int64_t minX = static_cast<std::int64_t>(std::ceil((brush.position.x - brush.radius - lattice.originX) / cellSize)) - 1;
			const std::int64_t minZ = static_cast<std::int64_t>(std::ceil((brush.position.y - brush.radius - lattice.originZ) / cellSize)) - 1;
			const std::int64_t maxX = static_cast<std::int64_t>(std::floor((brush.position.x + brush.radius - lattice.originX) / cellSize)) + 1;
			const std::int64_t maxZ = static_cast<std::int64_t>(std::floor((brush.position.y + brush.radius - lattice.originZ) / cellSize)) + 1;

			THROW_INTERNAL_ERROR_IF("A terrain brush covers too many samples", (maxX - minX) * (maxZ - minZ) > 64 * 1024 * 1024);

			const std::int64_t width = maxX - minX + 1;
			const std::int64_t depth = maxZ - minZ + 1;

			if (width <= 0 || depth <= 0)
				continue;

			std::vector<Point> points(static_cast<size_t>(width * depth));

			// calls 'function' with every sample of a tile which is a point of the square
			const auto forSamples = [&](const Target& target, const auto& function)
				{
					const std::int64_t offsetX = std::llround((target.position.x - lattice.originX) / cellSize) - minX;
					const std::int64_t offsetZ = std::llround((target.position.z - lattice.originZ) / cellSize) - minZ;
					const std::int64_t samples = target.tile->heightSamples;

					for (std::int64_t z = (std::max)(std::int64_t{ 0 }, -offsetZ); z < (std::min)(samples, depth - offsetZ); z++)
						for (std::int64_t x = (std::max)(std::int64_t{ 0 }, -offsetX); x < (std::min)(samples, width - offsetX); x++)
							function(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z), points[static_cast<size_t>((z + offsetZ) * width + x + offsetX)]);
				};

			for (const size_t index : lattice.targets)
			{
				const Target& target = targets[index];

				forSamples(target, [&](std::uint32_t x, std::uint32_t z, Point& point)
					{
						const float low = target.position.y + target.tile->lowestHeight;

						if (!point.exists)
						{
							point.exists = true;
							point.height = target.position.y + target.tile->GetSampleHeight(x, z);
						}

						point.lowest = (std::max)(point.lowest, low);
						point.highest = (std::min)(point.highest, low + target.tile->heightRange);
					});
			}

			for (std::int64_t z = 1; z + 1 < depth; z++)
				for (std::int64_t x = 1; x + 1 < width; x++)
				{
					Point& point = points[static_cast<size_t>(z * width + x)];

					const float weight = point.exists
						? GetWeight(brush, static_cast<float>(lattice.originX + static_cast<double>(minX + x) * cellSize),
							static_cast<float>(lattice.originZ + static_cast<double>(minZ + z) * cellSize))
						: 0.0f;

					if (weight <= 0.0f)
						continue;

					float average = point.height;

					if (usesNeighbors)
					{
						float sum = 0.0f;
						int neighbors = 0;

						for (std::int64_t stepZ = -1; stepZ <= 1; stepZ++)
							for (std::int64_t stepX = -1; stepX <= 1; stepX++)
							{
								const Point& other = points[static_cast<size_t>((z + stepZ) * width + x + stepX)];

								if ((stepX != 0 || stepZ != 0) && other.exists)
								{
									sum += other.height;
									neighbors++;
								}
							}

						if (neighbors != 0)
							average = sum / static_cast<float>(neighbors);
					}

					point.result = change(point.height, weight, average);

					// ranges which don't meet leave each tile to itself
					if (point.lowest <= point.highest)
						point.result = std::clamp(point.result, point.lowest, point.highest);

					point.isChanged = true;
				}

			for (const size_t index : lattice.targets)
			{
				const Target& target = targets[index];
				const TerrainTileData& tile = *target.tile;

				std::uint32_t lowX = UINT32_MAX, lowZ = UINT32_MAX, highX = 0, highZ = 0;
				std::vector<std::pair<size_t, std::uint16_t>> values;

				forSamples(target, [&](std::uint32_t x, std::uint32_t z, const Point& point)
					{
						if (!point.isChanged)
							return;

						const size_t sample = size_t{ z } * tile.heightSamples + x;
						const std::uint16_t value = tile.QuantizeHeight(point.result - target.position.y);

						if (value == tile.heights[sample])
							return;

						values.emplace_back(sample, value);
						lowX = (std::min)(lowX, x);
						lowZ = (std::min)(lowZ, z);
						highX = (std::max)(highX, x);
						highZ = (std::max)(highZ, z);
					});

				// a tile which stays as it is keeps being shared
				if (values.empty())
					continue;

				TerrainTileData& editable = Edit(scene, target.entity);

				for (const auto& [sample, value] : values)
					editable.heights[sample] = value;

				Record(editable, TerrainGrid::Heights, { lowX, lowZ, highX - lowX + 1, highZ - lowZ + 1 });
				count += values.size();
			}
		}

		return count;
	}
}

void TerrainEditing::SetHeights(Scene& scene, Entity entity, const GridRect& samples, std::span<const float> heights)
{
	CheckRect(samples, GetTerrain(scene, entity).tile->heightSamples, heights.size(), 1);

	for (const float height : heights)
	{
		THROW_INTERNAL_ERROR_IF("A height of terrain is not a number", std::isnan(height));
	}

	TerrainTileData& tile = Edit(scene, entity);

	for (std::uint32_t z = 0; z < samples.depth; z++)
		for (std::uint32_t x = 0; x < samples.width; x++)
			tile.SetSampleHeight(samples.x + x, samples.z + z, heights[size_t{ z } * samples.width + x]);

	Record(tile, TerrainGrid::Heights, samples);
}

void TerrainEditing::SetStoredHeights(Scene& scene, Entity entity, const GridRect& samples, std::span<const std::uint16_t> heights)
{
	CheckRect(samples, GetTerrain(scene, entity).tile->heightSamples, heights.size(), 1);

	TerrainTileData& tile = Edit(scene, entity);

	for (std::uint32_t z = 0; z < samples.depth; z++)
		std::ranges::copy(heights.subspan(size_t{ z } * samples.width, samples.width),
			tile.heights.begin() + static_cast<std::ptrdiff_t>(size_t{ samples.z + z } * tile.heightSamples + samples.x));

	Record(tile, TerrainGrid::Heights, samples);
}

void TerrainEditing::SetTile(Scene& scene, Entity entity, std::shared_ptr<const TerrainTileData> tile)
{
	TerrainComponent& terrain = GetTerrain(scene, entity);

	THROW_INTERNAL_ERROR_IF("Tried to give terrain no tile", tile == nullptr);
	tile->Validate();

	const TerrainTileData& old = *terrain.tile;

	THROW_INTERNAL_ERROR_IF("A tile of terrain is only replaced by one of the same size, samples and heights",
		tile->size != old.size || tile->heightSamples != old.heightSamples || tile->lowestHeight != old.lowestHeight || tile->heightRange != old.heightRange);

	// a changed tile belongs to who changed it
	if (tile->changes.GetRevision() != 0)
	{
		std::shared_ptr<TerrainTileData> copy = std::make_shared<TerrainTileData>(*tile);
		copy->changes = {};
		tile = std::move(copy);
	}

	PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity);
	const PhysicsShape* current = physics != nullptr ? physics->description.shape.get() : nullptr;

	const bool follows = current != nullptr && current->GetType() == PhysicsShapeType::HeightField
		&& (current == terrain.collider.get() || TerrainAssets::IsShapeOf(static_cast<const PhysicsHeightFieldShape&>(*current), old));

	terrain.tile = std::move(tile);
	terrain.editable = nullptr;
	terrain.collider = nullptr;
	terrain.colliderRevision = 0;

	if (!follows)
		return;

	// the one which all who have this tile get, so that a file holds it once as it did before a change
	const std::shared_ptr<const PhysicsHeightFieldShape> shape = TerrainAssets::GetSharedShape(terrain.tile);
	const std::uint32_t samples = terrain.tile->heightSamples;

	physics->body->UpdateHeightField(*shape, { 0, 0, samples, samples });
	physics->description.shape = shape;
}

float TerrainEditing::GetBrushWeight(const TerrainBrush& brush, float x, float z)
{
	return GetWeight(brush, x, z);
}

void TerrainEditing::SetWeights(Scene& scene, Entity entity, const GridRect& texels, std::span<const std::uint8_t> weights)
{
	{
		const TerrainTileData& tile = *GetTerrain(scene, entity).tile;

		CheckRect(texels, tile.weightResolution, weights.size(), tile.layers.size());
	}

	TerrainTileData& tile = Edit(scene, entity);
	const size_t area = size_t{ texels.width } * texels.depth;
	const size_t layerCount = tile.layers.size();

	// scaled to a sum of 255 as TerrainTileData::NormalizeWeights does it
	for (std::uint32_t z = 0; z < texels.depth; z++)
		for (std::uint32_t x = 0; x < texels.width; x++)
		{
			const size_t texel = size_t{ z } * texels.width + x;
			std::uint32_t values[TerrainTileData::maxLayers] = {};
			std::uint32_t remainders[TerrainTileData::maxLayers] = {};
			std::uint32_t sum = 0;

			for (size_t layer = 0; layer < layerCount; layer++)
				sum += values[layer] = weights[layer * area + texel];

			if (sum == 0)
				values[0] = sum = 255;

			std::uint32_t total = 0;

			for (size_t layer = 0; layer < layerCount; layer++)
			{
				remainders[layer] = values[layer] * 255 % sum;
				total += values[layer] = values[layer] * 255 / sum;
			}

			for (; total < 255; total++)
			{
				const size_t largest = static_cast<size_t>(std::max_element(remainders, remainders + layerCount) - remainders);
				values[largest]++;
				remainders[largest] = 0;
			}

			for (std::uint32_t layer = 0; layer < layerCount; layer++)
				tile.SetWeight(layer, texels.x + x, texels.z + z, static_cast<std::uint8_t>(values[layer]));
		}

	Record(tile, TerrainGrid::Weights, texels);
}

void TerrainEditing::SetHoles(Scene& scene, Entity entity, const GridRect& cells, std::span<const std::uint8_t> holes)
{
	CheckRect(cells, GetTerrain(scene, entity).tile->GetCellCount(), holes.size(), 1);

	TerrainTileData& tile = Edit(scene, entity);

	for (std::uint32_t z = 0; z < cells.depth; z++)
		for (std::uint32_t x = 0; x < cells.width; x++)
			tile.SetHole(cells.x + x, cells.z + z, holes[size_t{ z } * cells.width + x] != 0);

	Record(tile, TerrainGrid::Holes, cells);
}

size_t TerrainEditing::Raise(Scene& scene, const TerrainBrush& brush, float metres)
{
	CheckBrush(brush);
	THROW_INTERNAL_ERROR_IF("A terrain brush needs a finite height", !std::isfinite(metres));

	return ChangeHeights(scene, brush, false, [metres](float height, float weight, float) { return height + metres * weight; });
}

size_t TerrainEditing::Flatten(Scene& scene, const TerrainBrush& brush, float height, float strength)
{
	CheckBrush(brush);
	THROW_INTERNAL_ERROR_IF("A terrain brush needs a finite height and a strength of at least 0", !std::isfinite(height) || !(strength >= 0.0f));

	return ChangeHeights(scene, brush, false, [height, strength](float current, float weight, float)
		{
			return current + (height - current) * (std::min)(strength * weight, 1.0f);
		});
}

size_t TerrainEditing::Smooth(Scene& scene, const TerrainBrush& brush, float strength)
{
	CheckBrush(brush);
	THROW_INTERNAL_ERROR_IF("A terrain brush needs a strength of at least 0", !(strength >= 0.0f));

	return ChangeHeights(scene, brush, true, [strength](float current, float weight, float average)
		{
			return current + (average - current) * (std::min)(strength * weight, 1.0f);
		});
}

size_t TerrainEditing::Paint(Scene& scene, const TerrainBrush& brush, std::uint32_t layer, float strength)
{
	CheckBrush(brush);
	THROW_INTERNAL_ERROR_IF("A terrain brush needs a strength of at least 0", !(strength >= 0.0f));
	THROW_INTERNAL_ERROR_IF("A tile of terrain has at most 8 layers", layer >= TerrainTileData::maxLayers);

	size_t count = 0;

	for (const Target& target : FindTiles(scene, brush, 0.0f))
	{
		const TerrainTileData& tile = *target.tile;
		const size_t layerCount = tile.layers.size();

		if (layer >= layerCount)
			continue;

		const double texelSize = static_cast<double>(tile.size) / tile.weightResolution;
		std::uint32_t firstX, lastX, firstZ, lastZ;

		if (!GetRange(target.position.x, 0.5 * texelSize, texelSize, tile.weightResolution, brush.position.x, brush.radius, firstX, lastX)
			|| !GetRange(target.position.z, 0.5 * texelSize, texelSize, tile.weightResolution, brush.position.y, brush.radius, firstZ, lastZ))
			continue;

		const size_t area = size_t{ tile.weightResolution } * tile.weightResolution;
		std::vector<std::pair<size_t, std::uint8_t>> values;
		std::uint32_t lowX = UINT32_MAX, lowZ = UINT32_MAX, highX = 0, highZ = 0;

		for (std::uint32_t z = firstZ; z <= lastZ; z++)
			for (std::uint32_t x = firstX; x <= lastX; x++)
			{
				const float amount = (std::min)(strength * GetWeight(brush,
					static_cast<float>(target.position.x + (x + 0.5) * texelSize), static_cast<float>(target.position.z + (z + 0.5) * texelSize)), 1.0f);

				const size_t texel = size_t{ z } * tile.weightResolution + x;
				const std::uint32_t current = tile.weights[layer * area + texel];

				if (amount <= 0.0f || current == 255)
					continue;

				// rounded up, so that a weak brush gets there too
				const std::uint32_t next = (std::min)(current + static_cast<std::uint32_t>(std::ceil(static_cast<float>(255 - current) * amount)), 255u);

				// the others share what is left in the proportion which they have
				std::uint32_t sum = 0;

				for (size_t other = 0; other < layerCount; other++)
					if (other != layer)
						sum += tile.weights[other * area + texel];

				std::uint32_t result[TerrainTileData::maxLayers] = {};
				std::uint32_t remainders[TerrainTileData::maxLayers] = {};
				std::uint32_t total = next;
				result[layer] = next;

				if (sum != 0)
					for (size_t other = 0; other < layerCount; other++)
					{
						if (other == layer)
							continue;

						const std::uint32_t part = tile.weights[other * area + texel] * (255 - next);

						total += result[other] = part / sum;
						remainders[other] = part % sum;
					}
				else
					total = result[layer] = 255;

				for (; total < 255; total++)
				{
					const size_t largest = static_cast<size_t>(std::max_element(remainders, remainders + layerCount) - remainders);
					result[largest]++;
					remainders[largest] = 0;
				}

				for (size_t other = 0; other < layerCount; other++)
					if (result[other] != tile.weights[other * area + texel])
						values.emplace_back(other * area + texel, static_cast<std::uint8_t>(result[other]));

				lowX = (std::min)(lowX, x);
				lowZ = (std::min)(lowZ, z);
				highX = (std::max)(highX, x);
				highZ = (std::max)(highZ, z);
				count++;
			}

		if (values.empty())
			continue;

		TerrainTileData& editable = Edit(scene, target.entity);

		for (const auto& [index, value] : values)
			editable.weights[index] = value;

		Record(editable, TerrainGrid::Weights, { lowX, lowZ, highX - lowX + 1, highZ - lowZ + 1 });
	}

	return count;
}

size_t TerrainEditing::SetHole(Scene& scene, const TerrainBrush& brush, bool isHole)
{
	CheckBrush(brush);

	size_t count = 0;

	for (const Target& target : FindTiles(scene, brush, 0.0f))
	{
		const TerrainTileData& tile = *target.tile;
		const double cellSize = tile.GetCellSize();
		std::uint32_t firstX, lastX, firstZ, lastZ;

		if (!GetRange(target.position.x, 0.5 * cellSize, cellSize, tile.GetCellCount(), brush.position.x, brush.radius, firstX, lastX)
			|| !GetRange(target.position.z, 0.5 * cellSize, cellSize, tile.GetCellCount(), brush.position.y, brush.radius, firstZ, lastZ))
			continue;

		std::vector<std::pair<std::uint32_t, std::uint32_t>> cells;
		std::uint32_t lowX = UINT32_MAX, lowZ = UINT32_MAX, highX = 0, highZ = 0;

		for (std::uint32_t z = firstZ; z <= lastZ; z++)
			for (std::uint32_t x = firstX; x <= lastX; x++)
			{
				const double distance = std::hypot(target.position.x + (x + 0.5) * cellSize - brush.position.x,
					target.position.z + (z + 0.5) * cellSize - brush.position.y);

				if (distance >= brush.radius || tile.IsHoleCell(x, z) == isHole)
					continue;

				cells.emplace_back(x, z);
				lowX = (std::min)(lowX, x);
				lowZ = (std::min)(lowZ, z);
				highX = (std::max)(highX, x);
				highZ = (std::max)(highZ, z);
			}

		if (cells.empty())
			continue;

		TerrainTileData& editable = Edit(scene, target.entity);

		for (const auto& [x, z] : cells)
			editable.SetHole(x, z, isHole);

		Record(editable, TerrainGrid::Holes, { lowX, lowZ, highX - lowX + 1, highZ - lowZ + 1 });
		count += cells.size();
	}

	return count;
}

void TerrainEditing::ApplyChanges(Scene& scene)
{
	scene.GetRegistry().ForEach<TerrainComponent, PhysicsComponent>([](Entity, TerrainComponent& terrain, PhysicsComponent& physics)
		{
			// another shape was given to the component
			if (terrain.collider == nullptr || physics.description.shape != terrain.collider || terrain.editable == nullptr)
				return;

			const TerrainTileData& tile = *terrain.editable;
			const std::uint64_t revision = tile.changes.GetRevision();

			if (revision == terrain.colliderRevision)
				return;

			const GridChangeLog<3>::Rects rects = tile.changes.GetSince(terrain.colliderRevision);

			// a hole is a property of the sample with the same indices
			GridRect changed = rects[static_cast<size_t>(TerrainGrid::Heights)];
			changed.Include(rects[static_cast<size_t>(TerrainGrid::Holes)]);

			terrain.colliderRevision = revision;

			if (changed.IsEmpty())
				return;

			terrain.collider->SetSamples(changed, tile.heights, tile.holes);
			physics.body->UpdateHeightField(*terrain.collider, changed);
		});
}
