#include "PaintedFoliageSystem.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneTableTypes.h"
#include "Terrain/TerrainQueries.h"

#include "Components/HierarchyComponent.h"
#include "Components/IdComponent.h"
#include "Components/PaintedFoliageComponent.h"
#include "Components/TerrainComponent.h"
#include "Components/TerrainLockedComponent.h"
#include "Components/TransformComponent.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

// what was scattered, and from what
struct PaintedFoliageState
{
	std::shared_ptr<const PaintedFoliage> paint;
	std::shared_ptr<const TerrainTileData> tile;
	std::uint64_t revision = 0; // of the tile
	DirectX::XMFLOAT3 position = {};
	std::uint32_t side = 0; // squares per side

	struct Square
	{
		std::vector<std::shared_ptr<const FoliageField>> fields; // of each entry, null where nothing grows
		bool isDirty = true;
	};

	std::vector<Square> squares;
	size_t next = 0; // where the next call goes on, so that none waits forever under a brush
};

namespace
{
	DirectX::XMFLOAT3 GetPosition(const Scene& scene, Entity entity)
	{
		const Registry& registry = scene.GetRegistry();
		DirectX::XMMATRIX world = registry.Get<TransformComponent>(entity).CalculateLocalTransform();

		for (Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull(); parent = registry.Get<HierarchyComponent>(parent).parent)
			world = DirectX::XMMatrixMultiply(world, registry.Get<TransformComponent>(parent).CalculateLocalTransform());

		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, world.r[3]);

		return result;
	}

	// the squares which touch the rectangle in metres from the corner of the tile
	void MarkArea(PaintedFoliageState& state, float minX, float minZ, float maxX, float maxZ)
	{
		const float size = state.tile->size / static_cast<float>(state.side);
		const auto index = [&](float value)
			{
				return static_cast<std::uint32_t>(std::clamp(std::floor(value / size), 0.0f, static_cast<float>(state.side - 1)));
			};

		for (std::uint32_t z = index(minZ); z <= index(maxZ); z++)
			for (std::uint32_t x = index(minX); x <= index(maxX); x++)
				state.squares[size_t{ z } * state.side + x].isDirty = true;
	}

	void MarkRect(PaintedFoliageState& state, const GridRect& rect, float spacing, float offset)
	{
		if (rect.IsEmpty())
			return;

		// one spacing around, since a change of a sample reaches into the cells beside it
		MarkArea(state, (static_cast<float>(rect.x) + offset - 1.0f) * spacing, (static_cast<float>(rect.z) + offset - 1.0f) * spacing,
			(static_cast<float>(rect.x + rect.width) + offset) * spacing, (static_cast<float>(rect.z + rect.depth) + offset) * spacing);
	}

	void MarkMapChanges(PaintedFoliageState& state, const PaintedFoliage& before, const PaintedFoliage& after)
	{
		const std::uint32_t resolution = after.resolution;
		const float texel = state.tile->size / static_cast<float>(resolution);
		const PaintedFoliage::Map empty(size_t{ resolution } * resolution, 0);

		for (size_t i = 0; i < after.entries.size(); i++)
		{
			const PaintedFoliage::Map* old = before.entries[i].density.get();
			const PaintedFoliage::Map* next = after.entries[i].density.get();

			if (old == next)
				continue;

			const std::uint8_t* a = old != nullptr ? old->data() : empty.data();
			const std::uint8_t* b = next != nullptr ? next->data() : empty.data();
			std::uint32_t lowX = resolution, lowZ = resolution, highX = 0, highZ = 0;

			for (std::uint32_t z = 0; z < resolution; z++)
			{
				const size_t row = size_t{ z } * resolution;

				if (std::memcmp(a + row, b + row, resolution) == 0)
					continue;

				for (std::uint32_t x = 0; x < resolution; x++)
					if (a[row + x] != b[row + x])
					{
						lowX = (std::min)(lowX, x);
						highX = (std::max)(highX, x);
					}

				lowZ = (std::min)(lowZ, z);
				highZ = z;
			}

			if (lowZ < resolution)
				MarkRect(state, { lowX, lowZ, highX - lowX + 1, highZ - lowZ + 1 }, texel, 0.5f);
		}
	}

	bool HasSameKinds(const PaintedFoliage& first, const PaintedFoliage& second)
	{
		return first.resolution == second.resolution && std::ranges::equal(first.entries, second.entries, {}, &PaintedFoliage::Entry::kind, &PaintedFoliage::Entry::kind);
	}

	void Update(PaintedFoliageComponent& component, const std::shared_ptr<const TerrainTileData>& tile, DirectX::XMFLOAT3 position, size_t budget)
	{
		const PaintedFoliage& paint = *component.paint;
		const std::uint32_t side = PaintedFoliageScatter::GetSquaresPerSide(tile->size);

		const bool isNew = component.state == nullptr || component.state->side != side
			|| component.state->position.x != position.x || component.state->position.y != position.y || component.state->position.z != position.z;

		if (isNew)
		{
			component.state = std::make_shared<PaintedFoliageState>();
			component.state->side = side;
			component.state->position = position;
			component.state->squares.resize(size_t{ side } * side);
			budget = SIZE_MAX;
		}

		PaintedFoliageState& state = *component.state;

		if (state.tile != tile)
		{
			state.tile = tile;
			state.revision = tile->changes.GetRevision();

			for (PaintedFoliageState::Square& square : state.squares)
				square.isDirty = true;
		}
		else if (state.revision != tile->changes.GetRevision())
		{
			const GridChangeLog<3>::Rects rects = tile->changes.GetSince(state.revision);
			state.revision = tile->changes.GetRevision();

			MarkRect(state, rects[static_cast<size_t>(TerrainGrid::Heights)], tile->GetCellSize(), 0.0f);
			MarkRect(state, rects[static_cast<size_t>(TerrainGrid::Holes)], tile->GetCellSize(), 0.5f);
			MarkRect(state, rects[static_cast<size_t>(TerrainGrid::Weights)], tile->size / static_cast<float>(tile->weightResolution), 0.5f);
		}

		if (state.paint != component.paint)
		{
			if (state.paint != nullptr && HasSameKinds(*state.paint, paint))
				MarkMapChanges(state, *state.paint, paint);
			else
			{
				for (PaintedFoliageState::Square& square : state.squares)
				{
					square.fields.clear();
					square.isDirty = true;
				}
			}

			state.paint = component.paint;
		}

		const size_t first = state.next;

		for (size_t step = 0; step < state.squares.size() && budget > 0; step++)
		{
			const size_t i = (first + step) % state.squares.size();
			PaintedFoliageState::Square& square = state.squares[i];

			if (!square.isDirty)
				continue;

			square.fields.resize(paint.entries.size());

			for (size_t entry = 0; entry < paint.entries.size(); entry++)
				square.fields[entry] = PaintedFoliageScatter::ScatterSquare(*tile, position, paint, entry,
					static_cast<std::uint32_t>(i % side), static_cast<std::uint32_t>(i / side));

			square.isDirty = false;
			state.next = (i + 1) % state.squares.size();
			budget--;
		}
	}

	struct SavedKind
	{
		std::string name;
		std::string model;
		float density = 0.0f;
		float minScale = 0.0f;
		float maxScale = 0.0f;
		DirectX::XMFLOAT3 baseColor = {};
		DirectX::XMFLOAT3 tipColor = {};
		float maxSlope = 0.0f;
		float minHeight = 0.0f;
		float maxHeight = 0.0f;
		std::string layer;
		float minLayerWeight = 0.0f;
		float drawDistance = 0.0f;
	};

	// component
	struct SavedPaintedFoliage
	{
		std::uint32_t paint = SceneTables::noIndex;
		FoliageSettings settings;
	};

	void Describe(TypeBuilder<SavedKind>& type)
	{
		type.SetName("PaintedFoliageKind");
		type.Field("name", &SavedKind::name);
		type.Field("model", &SavedKind::model);
		type.Field("density", &SavedKind::density);
		type.Field("minScale", &SavedKind::minScale);
		type.Field("maxScale", &SavedKind::maxScale);
		type.Field("baseColor", &SavedKind::baseColor);
		type.Field("tipColor", &SavedKind::tipColor);
		type.Field("maxSlope", &SavedKind::maxSlope);
		type.Field("minHeight", &SavedKind::minHeight);
		type.Field("maxHeight", &SavedKind::maxHeight);
		type.Field("layer", &SavedKind::layer);
		type.Field("minLayerWeight", &SavedKind::minLayerWeight);
		type.Field("drawDistance", &SavedKind::drawDistance);
	}

	void Describe(TypeBuilder<SavedPaintedFoliage>& type)
	{
		type.SetName("PaintedFoliage");
		type.Field("paint", &SavedPaintedFoliage::paint);
		type.Field("settings", &SavedPaintedFoliage::settings);
	}
}

void PaintedFoliageSystem::Collect(Scene& scene, std::vector<Field>& fields, size_t budget)
{
	// shared between the components, so that a large landscape doesn't cost more in a frame than a small one
	const size_t components = (std::max)(scene.GetRegistry().Count<PaintedFoliageComponent>(), static_cast<decltype(scene.GetRegistry().Count<PaintedFoliageComponent>())>(1));

	if (budget != SIZE_MAX)
		budget = (std::max)(budget / static_cast<size_t>(components), size_t{ 1 });

	scene.GetRegistry().ForEach<PaintedFoliageComponent, TerrainComponent>([&](Entity entity, PaintedFoliageComponent& component, const TerrainComponent& terrain)
		{
			if (!scene.IsAlive(entity) || component.paint == nullptr || terrain.tile == nullptr || component.paint->entries.empty())
			{
				component.state = nullptr;
				return;
			}

			Update(component, terrain.tile, GetPosition(scene, entity), budget);

			for (const PaintedFoliageState::Square& square : component.state->squares)
				for (size_t entry = 0; entry < square.fields.size(); entry++)
					if (square.fields[entry] != nullptr && entry < component.paint->entries.size())
						fields.push_back({ square.fields[entry], PaintedFoliageScatter::GetSettings(*component.paint->entries[entry].kind, component.settings) });
		});
}

size_t PaintedFoliageSystem::Paint(Scene& scene, const TerrainBrush& brush, const std::string& kind, float amount)
{
	THROW_INTERNAL_ERROR_IF("A foliage brush needs a finite position, a radius above 0 and a finite amount",
		!(std::isfinite(brush.position.x) && std::isfinite(brush.position.y) && brush.radius > 0.0f && std::isfinite(amount)));

	size_t count = 0;

	scene.GetRegistry().ForEach<PaintedFoliageComponent, TerrainComponent>([&](Entity entity, PaintedFoliageComponent& component, const TerrainComponent& terrain)
		{
			if (!scene.IsAlive(entity) || component.paint == nullptr || terrain.tile == nullptr
				|| scene.GetRegistry().Has<TerrainLockedComponent>(entity))
				return;

			const PaintedFoliage& paint = *component.paint;
			const auto found = std::ranges::find_if(paint.entries, [&](const PaintedFoliage::Entry& entry) { return entry.kind->name == kind; });

			if (found == paint.entries.end())
				return;

			const DirectX::XMFLOAT3 position = GetPosition(scene, entity);
			const float texel = terrain.tile->size / static_cast<float>(paint.resolution);
			const std::uint32_t last = paint.resolution - 1;

			const float reachX = brush.position.x - position.x;
			const float reachZ = brush.position.y - position.z;

			if (reachX + brush.radius < 0.0f || reachX - brush.radius > terrain.tile->size
				|| reachZ + brush.radius < 0.0f || reachZ - brush.radius > terrain.tile->size)
				return;

			const auto clampTexel = [&](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0f, static_cast<float>(last))); };
			const std::uint32_t firstX = clampTexel(std::floor((reachX - brush.radius) / texel - 0.5f));
			const std::uint32_t lastX = clampTexel(std::ceil((reachX + brush.radius) / texel - 0.5f));
			const std::uint32_t firstZ = clampTexel(std::floor((reachZ - brush.radius) / texel - 0.5f));
			const std::uint32_t lastZ = clampTexel(std::ceil((reachZ + brush.radius) / texel - 0.5f));

			std::shared_ptr<PaintedFoliage::Map> map;

			for (std::uint32_t z = firstZ; z <= lastZ; z++)
				for (std::uint32_t x = firstX; x <= lastX; x++)
				{
					const float weight = TerrainEditing::GetBrushWeight(brush, position.x + (static_cast<float>(x) + 0.5f) * texel,
						position.z + (static_cast<float>(z) + 0.5f) * texel);

					if (weight <= 0.0f || amount == 0.0f)
						continue;

					const size_t index = size_t{ z } * paint.resolution + x;
					const int current = map != nullptr ? (*map)[index] : found->density != nullptr ? (*found->density)[index] : 0;

					// rounded away from 0, so that a weak brush gets there too
					const int step = static_cast<int>(std::ceil((std::min)(std::abs(amount) * weight, 1.0f) * 255.0f));
					const int next = std::clamp(current + (amount > 0.0f ? step : -step), 0, 255);

					if (next == current)
						continue;

					if (map == nullptr)
						map = found->density != nullptr ? std::make_shared<PaintedFoliage::Map>(*found->density)
							: std::make_shared<PaintedFoliage::Map>(size_t{ paint.resolution } * paint.resolution, std::uint8_t{ 0 });

					(*map)[index] = static_cast<std::uint8_t>(next);
					count++;
				}

			if (map == nullptr)
				return;

			std::shared_ptr<PaintedFoliage> changed = std::make_shared<PaintedFoliage>(paint);
			std::shared_ptr<const PaintedFoliage::Map>& target = changed->entries[static_cast<size_t>(found - paint.entries.begin())].density;

			target = std::ranges::any_of(*map, [](std::uint8_t value) { return value != 0; }) ? std::move(map) : nullptr;

			component.paint = std::move(changed);
		});

	return count;
}

void FoliageKindTable::Write(SceneTableWriter& context, const FoliagePaintKind& kind)
{
	context.writer.Write(SavedKind{ kind.name, kind.model, kind.density, kind.minScale, kind.maxScale, kind.baseColor, kind.tipColor,
		kind.maxSlope, kind.minHeight, kind.maxHeight, kind.layer, kind.minLayerWeight, kind.drawDistance });

	SceneTables::WriteBlock(context.writer.GetValues(), kind.vertices);
}

std::shared_ptr<FoliagePaintKind> FoliageKindTable::Read(SceneTableReader& context)
{
	SavedKind saved;
	context.ReadObject(saved);

	std::shared_ptr<FoliagePaintKind> kind = std::make_shared<FoliagePaintKind>();
	kind->name = std::move(saved.name);
	kind->model = std::move(saved.model);
	kind->density = saved.density;
	kind->minScale = saved.minScale;
	kind->maxScale = saved.maxScale;
	kind->baseColor = saved.baseColor;
	kind->tipColor = saved.tipColor;
	kind->maxSlope = saved.maxSlope;
	kind->minHeight = saved.minHeight;
	kind->maxHeight = saved.maxHeight;
	kind->layer = std::move(saved.layer);
	kind->minLayerWeight = saved.minLayerWeight;
	kind->drawDistance = saved.drawDistance;
	kind->vertices = SceneTables::ReadBlock<FoliageVertex>(context.reader.GetValues());

	try
	{
		kind->Validate();
	}
	catch (...)
	{
		context.Refuse(SceneContent::GetExceptionReason());
	}

	return kind;
}

void PaintedFoliageTable::Write(SceneTableWriter& context, const PaintedFoliage& paint)
{
	PacketWriter& values = context.writer.GetValues();

	values.Write(paint.resolution);
	values.Write(static_cast<std::uint32_t>(paint.entries.size()));

	for (const PaintedFoliage::Entry& entry : paint.entries)
	{
		values.Write(context.tables.Add<FoliageKindTable>(entry.kind));
		SceneTables::WriteBlock(values, entry.density != nullptr ? *entry.density : PaintedFoliage::Map{});
	}
}

std::shared_ptr<PaintedFoliage> PaintedFoliageTable::Read(SceneTableReader& context)
{
	PacketReader& values = context.reader.GetValues();

	std::shared_ptr<PaintedFoliage> paint = std::make_shared<PaintedFoliage>();
	paint->resolution = values.Read<std::uint32_t>();

	const std::uint32_t count = values.ReadCount(sizeof(std::uint32_t));

	THROW_INTERNAL_ERROR_IF("Painted foliage is damaged", !values.IsValid() || count > PaintedFoliage::maxKinds);

	for (std::uint32_t i = 0; i < count; i++)
	{
		const std::uint32_t kind = values.Read<std::uint32_t>();
		PaintedFoliage::Map map = SceneTables::ReadBlock<std::uint8_t>(values);
		const SceneTableEntry& entry = context.tables.Get<FoliageKindTable>(kind);

		if (!entry.problem.empty() || entry.object == nullptr)
		{
			context.Refuse(entry.problem);
			continue;
		}

		PaintedFoliage::Entry& added = paint->entries.emplace_back();
		added.kind = std::static_pointer_cast<const FoliagePaintKind>(entry.object);

		if (!map.empty())
			added.density = std::make_shared<const PaintedFoliage::Map>(std::move(map));
	}

	try
	{
		paint->Validate();
	}
	catch (...)
	{
		context.Refuse(SceneContent::GetExceptionReason());
	}

	return paint;
}

ComponentType CreatePaintedFoliageComponentType()
{
	ComponentType type;
	type.name = GetType<SavedPaintedFoliage>().GetName();

	type.has = [](const Registry& registry, Entity entity) { return registry.Has<PaintedFoliageComponent>(entity); };

	type.canWrite = [](ComponentSaveContext& context, Entity entity)
		{
			if (context.scene.GetRegistry().Get<PaintedFoliageComponent>(entity).paint != nullptr)
				return true;

			context.issues.push_back(std::format("Entity {}: PaintedFoliageComponent has no maps and is not saved", context.scene.GetDisplayName(entity)));

			return false;
		};

	type.write = [](ComponentSaveContext& context, Entity entity)
		{
			const PaintedFoliageComponent& component = context.scene.GetRegistry().Get<PaintedFoliageComponent>(entity);

			SavedPaintedFoliage saved;
			saved.paint = context.tables.Add<PaintedFoliageTable>(component.paint);
			saved.settings = component.settings;

			context.writer.Write(saved);
		};

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedPaintedFoliage saved;
			const size_t issueCount = context.reader.GetIssues().size();

			THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(saved));

			if (context.reader.GetIssues().size() != issueCount)
			{
				context.Report(entity, "PaintedFoliageComponent", context.reader.GetIssues()[issueCount]);
				return;
			}

			const SceneTableEntry& entry = context.tables.Get<PaintedFoliageTable>(saved.paint);

			if (entry.object == nullptr || !entry.problem.empty())
			{
				context.Report(entity, "PaintedFoliageComponent", entry.problem);
				return;
			}

			THROW_INTERNAL_ERROR_IF("An entity has a component twice", context.scene.GetRegistry().Has<PaintedFoliageComponent>(entity));

			PaintedFoliageComponent& component = context.scene.GetRegistry().Add<PaintedFoliageComponent>(entity);
			component.settings = saved.settings;
			component.paint = std::static_pointer_cast<const PaintedFoliage>(entry.object);
		};

	return type;
}
