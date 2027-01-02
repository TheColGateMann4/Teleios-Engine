#include "EditorTerrain.h"

#include "EditorTerrainCommands.h"
#include "EditorWorld.h"

#include "Assets/ModelContent.h"
#include "Macros/ErrorMacros.h"
#include "Scene/ModelData.h"
#include "Scene/Scene.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/PaintedFoliageComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainQueries.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	constexpr size_t maxModelVertices = 30000;

	const TerrainTileData* GetTile(const Scene& scene, Entity entity)
	{
		const TerrainComponent* terrain = entity.IsNull() ? nullptr : scene.GetRegistry().TryGet<TerrainComponent>(entity);

		return terrain != nullptr ? terrain->tile.get() : nullptr;
	}

	std::shared_ptr<const PaintedFoliage> GetPaint(const Scene& scene, Entity entity)
	{
		const PaintedFoliageComponent* component = scene.GetRegistry().TryGet<PaintedFoliageComponent>(entity);

		return component != nullptr ? component->paint : nullptr;
	}

	std::uint64_t GetId(const Scene& scene, Entity entity)
	{
		return scene.GetRegistry().Get<IdComponent>(entity).id;
	}

	bool HasSameLayers(const TerrainTileData& first, const TerrainTileData& second)
	{
		return std::ranges::equal(first.layers, second.layers, {}, &TerrainLayer::name, &TerrainLayer::name);
	}

	// a new tile for each one with the layers of 'tile', as 'change' makes it from the old one
	bool ChangeTiles(EditorDocument& document, std::uint64_t tile, const std::function<void(TerrainTileData& next, Entity entity)>& change)
	{
		const Scene& scene = document.GetScene();
		const TerrainTileData* first = GetTile(scene, document.Find(tile));

		if (first == nullptr)
			return false;

		std::vector<EditorTerrainCommand::Change> changes;

		try
		{
			for (const Entity entity : EditorTerrain::GetTiles(document))
			{
				const TerrainTileData& data = *GetTile(scene, entity);

				if (!HasSameLayers(data, *first))
					continue;

				const std::shared_ptr<const TerrainTileData> before = scene.GetRegistry().Get<TerrainComponent>(entity).tile;
				const std::shared_ptr<TerrainTileData> next = std::make_shared<TerrainTileData>(*before);
				next->changes = {};
				change(*next, entity);
				next->Validate();

				// a copy, since the old one may be the one which the entity still changes
				std::shared_ptr<TerrainTileData> old = std::make_shared<TerrainTileData>(*before);
				old->changes = {};

				EditorTerrainCommand::Change& added = changes.emplace_back();
				added.id = GetId(scene, entity);
				added.tileBefore = scene.GetRegistry().Get<TerrainComponent>(entity).editable == before ? std::move(old) : before;
				added.tileAfter = next;
			}
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			document.Report(exception.GetErrorString());

			return false;
		}

		return !changes.empty() && document.Execute(std::make_unique<EditorTerrainCommand>(std::move(changes)));
	}

	// other painted foliage for each tile, as 'change' makes it. Null from it: the tile has none
	bool ChangePaint(EditorDocument& document,
		const std::function<std::shared_ptr<const PaintedFoliage>(const std::shared_ptr<const PaintedFoliage>& paint, const TerrainTileData& tile)>& change)
	{
		const Scene& scene = document.GetScene();
		std::vector<EditorTerrainCommand::Change> changes;

		for (const Entity entity : EditorTerrain::GetTiles(document))
		{
			const std::shared_ptr<const PaintedFoliage> before = GetPaint(scene, entity);
			const std::shared_ptr<const PaintedFoliage> after = change(before, *GetTile(scene, entity));

			if (after == before)
				continue;

			EditorTerrainCommand::Change& added = changes.emplace_back();
			added.id = GetId(scene, entity);
			added.changesPaint = true;
			added.paintBefore = before;
			added.paintAfter = after;
		}

		return !changes.empty() && document.Execute(std::make_unique<EditorTerrainCommand>(std::move(changes)));
	}

	std::ptrdiff_t FindEntry(const PaintedFoliage& paint, const std::string& name)
	{
		for (size_t i = 0; i < paint.entries.size(); i++)
			if (paint.entries[i].kind->name == name)
				return static_cast<std::ptrdiff_t>(i);

		return -1;
	}

	DirectX::XMINT2 GetStep(TerrainEdge side)
	{
		switch (side)
		{
			case TerrainEdge::LowX:
				return { -1, 0 };
			case TerrainEdge::HighX:
				return { 1, 0 };
			case TerrainEdge::LowZ:
				return { 0, -1 };
			case TerrainEdge::HighZ:
			default:
				return { 0, 1 };
		}
	}

	// the tile of the same size whose corner is there
	Entity FindAtCorner(const EditorDocument& document, float x, float z, float size)
	{
		const Scene& scene = document.GetScene();

		for (const Entity entity : EditorTerrain::GetTiles(document))
		{
			const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(scene, entity);

			if (GetTile(scene, entity)->size == size && std::abs(position.x - x) < size * 0.01f && std::abs(position.z - z) < size * 0.01f)
				return entity;
		}

		return {};
	}

	// gives the new tile the heights of all around it at its edges, and fades them into its own over a quarter of it
	void FitEdges(const EditorDocument& document, TerrainTileData& tile, DirectX::XMFLOAT3 position, float baseHeight)
	{
		const Scene& scene = document.GetScene();
		const std::uint32_t cells = tile.GetCellCount();
		const float fade = static_cast<float>(cells) * 0.25f;

		struct Neighbor
		{
			const TerrainTileData* tile;
			float y;
			int x; // -1, 0 or 1
			int z;
		};

		std::vector<Neighbor> neighbors;

		for (int z = -1; z <= 1; z++)
			for (int x = -1; x <= 1; x++)
			{
				if (x == 0 && z == 0)
					continue;

				const Entity entity = FindAtCorner(document, position.x + static_cast<float>(x) * tile.size, position.z + static_cast<float>(z) * tile.size, tile.size);
				const TerrainTileData* data = GetTile(scene, entity);

				if (data != nullptr && data->heightSamples == tile.heightSamples)
					neighbors.push_back({ data, EditorTerrain::GetPosition(scene, entity).y, x, z });
			}

		for (std::uint32_t z = 0; z <= cells; z++)
			for (std::uint32_t x = 0; x <= cells; x++)
			{
				const float base = position.y + baseHeight;
				float sum = 0.0f;
				float weights = 0.0f;
				float strongest = 0.0f;
				std::optional<float> exact;

				for (const Neighbor& neighbor : neighbors)
				{
					// the nearest sample which both have
					const std::uint32_t nearX = neighbor.x < 0 ? 0 : neighbor.x > 0 ? cells : x;
					const std::uint32_t nearZ = neighbor.z < 0 ? 0 : neighbor.z > 0 ? cells : z;
					const float distance = std::hypot(static_cast<float>(x) - static_cast<float>(nearX), static_cast<float>(z) - static_cast<float>(nearZ));

					if (distance >= fade)
						continue;

					const float height = neighbor.y + neighbor.tile->GetSampleHeight(neighbor.x < 0 ? cells : neighbor.x > 0 ? 0 : x,
						neighbor.z < 0 ? cells : neighbor.z > 0 ? 0 : z);

					if (distance == 0.0f)
					{
						exact = height;
						break;
					}

					const float t = 1.0f - distance / fade;
					const float part = t * t * (3.0f - 2.0f * t);

					sum += (height - base) * part / distance;
					weights += part / distance;
					strongest = (std::max)(strongest, part);
				}

				const float height = exact ? *exact : weights > 0.0f ? base + sum / weights * strongest : base;

				tile.SetSampleHeight(x, z, height - position.y);
			}
	}

	// rows of vertices around the Y axis, from one ring to the next
	void AddRing(std::vector<FoliageVertex>& vertices, float lowRadius, float lowHeight, float highRadius, float highHeight, unsigned int sides)
	{
		const float slope = std::atan2(lowRadius - highRadius, highHeight - lowHeight);

		const auto make = [&](float angle, float radius, float height)
			{
				return FoliageVertex{ { std::cos(angle) * radius, height, std::sin(angle) * radius },
					{ std::cos(angle) * std::cos(slope), std::sin(slope), std::sin(angle) * std::cos(slope) } };
			};

		for (unsigned int i = 0; i < sides; i++)
		{
			const float first = DirectX::XM_2PI * static_cast<float>(i) / static_cast<float>(sides);
			const float second = DirectX::XM_2PI * static_cast<float>(i + 1) / static_cast<float>(sides);

			vertices.push_back(make(first, lowRadius, lowHeight));
			vertices.push_back(make(first, highRadius, highHeight));
			vertices.push_back(make(second, lowRadius, lowHeight));

			if (highRadius > 0.0f)
			{
				vertices.push_back(make(second, lowRadius, lowHeight));
				vertices.push_back(make(first, highRadius, highHeight));
				vertices.push_back(make(second, highRadius, highHeight));
			}
		}
	}
}

std::vector<TerrainLayer> EditorTerrain::GetDefaultLayers()
{
	const auto make = [](const char* name, DirectX::XMFLOAT3 tint)
		{
			TerrainLayer layer{ name };
			layer.tint = tint;

			return layer;
		};

	return { make("Grass", { 0.2f, 0.36f, 0.1f }), make("Dirt", { 0.4f, 0.27f, 0.15f }), make("Rock", { 0.42f, 0.4f, 0.37f }),
		make("Sand", { 0.72f, 0.6f, 0.38f }) };
}

std::vector<Entity> EditorTerrain::GetTiles(const EditorDocument& document)
{
	const Scene& scene = document.GetScene();
	std::vector<std::pair<std::uint64_t, Entity>> tiles;

	scene.GetRegistry().ForEach<TerrainComponent, IdComponent>([&](Entity entity, const TerrainComponent& terrain, const IdComponent& id)
		{
			if (document.IsListed(entity) && terrain.tile != nullptr)
				tiles.emplace_back(id.id, entity);
		});

	std::ranges::sort(tiles, {}, &std::pair<std::uint64_t, Entity>::first);

	std::vector<Entity> result;

	for (const auto& [id, entity] : tiles)
		result.push_back(entity);

	return result;
}

Entity EditorTerrain::FindTileAt(const EditorDocument& document, float x, float z)
{
	const Scene& scene = document.GetScene();

	for (const Entity entity : GetTiles(document))
	{
		const DirectX::XMFLOAT3 position = GetPosition(scene, entity);
		const float size = GetTile(scene, entity)->size;

		if (x >= position.x && x <= position.x + size && z >= position.z && z <= position.z + size)
			return entity;
	}

	return {};
}

DirectX::XMFLOAT3 EditorTerrain::GetPosition(const Scene& scene, Entity entity)
{
	DirectX::XMFLOAT3 result;
	DirectX::XMStoreFloat3(&result, EditorWorld::Get(scene.GetRegistry(), entity).r[3]);

	return result;
}

bool EditorTerrain::Create(EditorDocument& document, const EditorTerrainOptions& options, DirectX::XMFLOAT3 point)
{
	TerrainTileData tile;

	try
	{
		THROW_INTERNAL_ERROR_IF("Terrain needs 1 to 8 tiles along each side", options.tilesX < 1 || options.tilesX > 8 || options.tilesZ < 1 || options.tilesZ > 8);
		THROW_INTERNAL_ERROR_IF("The depth and height of terrain can't be negative", !(options.depth >= 0.0f && options.height >= 0.0f));

		tile = TerrainTileData::Create(options.size, options.heightSamples, -options.depth, options.depth + options.height,
			options.layers.empty() ? GetDefaultLayers() : options.layers, options.weightResolution);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		document.Report(exception.GetErrorString());

		return false;
	}

	for (std::uint32_t z = 0; z < tile.heightSamples; z++)
		for (std::uint32_t x = 0; x < tile.heightSamples; x++)
			tile.SetSampleHeight(x, z, 0.0f);

	const std::shared_ptr<const TerrainTileData> shared = std::make_shared<TerrainTileData>(std::move(tile));

	const DirectX::XMFLOAT3 corner = { point.x - options.size * static_cast<float>(options.tilesX) * 0.5f, point.y,
		point.z - options.size * static_cast<float>(options.tilesZ) * 0.5f };

	return document.Create([shared, corner, options](EditorContext& context)
		{
			std::vector<Entity> entities;

			for (std::uint32_t z = 0; z < options.tilesZ; z++)
				for (std::uint32_t x = 0; x < options.tilesX; x++)
				{
					const Entity entity = context.scene.CreateEntity("Terrain");
					context.scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(
						{ corner.x + shared->size * static_cast<float>(x), corner.y, corner.z + shared->size * static_cast<float>(z) });
					context.scene.AddTerrain(entity, shared);
					entities.push_back(entity);

					if (!options.hasBody || context.load.physics == nullptr)
						continue;

					PhysicsBodyDescription body;
					body.shape = TerrainAssets::GetSharedShape(shared);
					body.motionType = PhysicsMotionType::Static;
					context.scene.AddPhysicsBody(entity, *context.load.physics, body);
				}

			return entities;
		});
}

bool EditorTerrain::HasNeighbor(const EditorDocument& document, Entity tile, TerrainEdge side)
{
	const TerrainTileData* data = GetTile(document.GetScene(), tile);

	if (data == nullptr)
		return false;

	const DirectX::XMFLOAT3 position = GetPosition(document.GetScene(), tile);
	const DirectX::XMINT2 step = GetStep(side);

	return !FindAtCorner(document, position.x + static_cast<float>(step.x) * data->size, position.z + static_cast<float>(step.y) * data->size, data->size).IsNull();
}

bool EditorTerrain::AddBeside(EditorDocument& document, std::uint64_t tile, TerrainEdge side)
{
	const Scene& scene = document.GetScene();
	const Entity source = document.Find(tile);
	const TerrainTileData* data = GetTile(scene, source);

	if (data == nullptr || HasNeighbor(document, source, side))
		return false;

	DirectX::XMFLOAT3 position = GetPosition(scene, source);
	const DirectX::XMINT2 step = GetStep(side);
	position.x += static_cast<float>(step.x) * data->size;
	position.z += static_cast<float>(step.y) * data->size;

	TerrainTileData next = TerrainTileData::Create(data->size, data->heightSamples, data->lowestHeight, data->heightRange, data->layers, data->weightResolution);
	FitEdges(document, next, position, 0.0f);

	std::shared_ptr<PaintedFoliage> paint;
	FoliageSettings settings;

	if (const PaintedFoliageComponent* component = scene.GetRegistry().TryGet<PaintedFoliageComponent>(source); component != nullptr && component->paint != nullptr)
	{
		paint = std::make_shared<PaintedFoliage>(*component->paint);
		settings = component->settings;

		for (PaintedFoliage::Entry& entry : paint->entries)
			entry.density = nullptr;
	}

	const bool hasBody = scene.GetRegistry().Has<PhysicsComponent>(source);
	const std::shared_ptr<const TerrainTileData> shared = std::make_shared<TerrainTileData>(std::move(next));

	return document.Create([shared, position, paint, settings, hasBody](EditorContext& context)
		{
			const Entity entity = context.scene.CreateEntity("Terrain");
			context.scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);
			context.scene.AddTerrain(entity, shared);

			if (paint != nullptr)
			{
				PaintedFoliageComponent& component = context.scene.GetRegistry().Add<PaintedFoliageComponent>(entity);
				component.paint = paint;
				component.settings = settings;
			}

			if (hasBody && context.load.physics != nullptr)
			{
				PhysicsBodyDescription body;
				body.shape = TerrainAssets::GetSharedShape(shared);
				body.motionType = PhysicsMotionType::Static;
				context.scene.AddPhysicsBody(entity, *context.load.physics, body);
			}

			return std::vector<Entity>{ entity };
		});
}

bool EditorTerrain::AddLayer(EditorDocument& document, std::uint64_t tile, const TerrainLayer& layer)
{
	return ChangeTiles(document, tile, [&](TerrainTileData& next, Entity)
		{
			next.layers.push_back(layer);
			next.weights.resize(next.weights.size() + size_t{ next.weightResolution } * next.weightResolution, 0);
		});
}

bool EditorTerrain::ChangeLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index, const TerrainLayer& layer)
{
	return ChangeTiles(document, tile, [&](TerrainTileData& next, Entity)
		{
			next.layers.at(index) = layer;
		});
}

bool EditorTerrain::RemoveLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index)
{
	const TerrainTileData* data = GetTile(document.GetScene(), document.Find(tile));

	if (data == nullptr || data->layers.size() <= 1 || index >= data->layers.size())
		return false;

	return ChangeTiles(document, tile, [&](TerrainTileData& next, Entity)
		{
			const size_t area = size_t{ next.weightResolution } * next.weightResolution;

			next.layers.erase(next.layers.begin() + index);
			next.weights.erase(next.weights.begin() + static_cast<std::ptrdiff_t>(index * area),
				next.weights.begin() + static_cast<std::ptrdiff_t>((index + 1) * area));
			next.NormalizeWeights();
		});
}

bool EditorTerrain::FillLayer(EditorDocument& document, std::uint64_t tile, std::uint32_t index, const EditorFillRule& rule)
{
	const TerrainTileData* data = GetTile(document.GetScene(), document.Find(tile));

	if (data == nullptr || index >= data->layers.size())
		return false;

	return ChangeTiles(document, tile, [&](TerrainTileData& next, Entity entity)
		{
			const float y = GetPosition(document.GetScene(), entity).y;
			const float texel = next.size / static_cast<float>(next.weightResolution);
			const float blend = (std::max)(rule.blend, 0.001f);

			// 1 inside of the limits, fading out beyond them
			const auto within = [&](float value, float low, float high)
				{
					return std::clamp(1.0f + (std::min)(value - low, high - value) / blend, 0.0f, 1.0f);
				};

			for (std::uint32_t z = 0; z < next.weightResolution; z++)
				for (std::uint32_t x = 0; x < next.weightResolution; x++)
				{
					const float localX = (static_cast<float>(x) + 0.5f) * texel;
					const float localZ = (static_cast<float>(z) + 0.5f) * texel;
					const float height = y + TerrainQueries::GetHeight(next, localX, localZ).value_or(0.0f);
					const float normal = TerrainQueries::GetNormal(next, localX, localZ).value_or(DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f }).y;
					const float slope = DirectX::XMConvertToDegrees(std::acos(std::clamp(normal, -1.0f, 1.0f)));

					const float amount = within(slope, rule.minSlope, rule.maxSlope) * within(height, rule.minHeight, rule.maxHeight);

					if (amount <= 0.0f)
						continue;

					const std::uint32_t current = next.GetWeight(index, x, z);
					const std::uint32_t target = (std::max)(current, static_cast<std::uint32_t>(std::lround(amount * 255.0f)));
					const std::uint32_t others = 255 - current;
					std::uint32_t total = target;

					for (std::uint32_t layer = 0; layer < next.layers.size(); layer++)
					{
						if (layer == index)
							continue;

						const std::uint32_t weight = others == 0 ? 0 : next.GetWeight(layer, x, z) * (255 - target) / others;
						next.SetWeight(layer, x, z, static_cast<std::uint8_t>(weight));
						total += weight;
					}

					// what rounding left over goes to the painted one
					next.SetWeight(index, x, z, static_cast<std::uint8_t>(target + 255 - (std::min)(total, 255u)));
				}
		});
}

std::vector<std::shared_ptr<const FoliagePaintKind>> EditorTerrain::GetKinds(const EditorDocument& document)
{
	std::vector<std::shared_ptr<const FoliagePaintKind>> result;

	for (const Entity entity : GetTiles(document))
		if (const std::shared_ptr<const PaintedFoliage> paint = GetPaint(document.GetScene(), entity))
			for (const PaintedFoliage::Entry& entry : paint->entries)
				if (std::ranges::none_of(result, [&](const auto& kind) { return kind->name == entry.kind->name; }))
					result.push_back(entry.kind);

	return result;
}

bool EditorTerrain::AddKind(EditorDocument& document, FoliagePaintKind kind, std::string* name)
{
	const std::vector<std::shared_ptr<const FoliagePaintKind>> kinds = GetKinds(document);

	if (kinds.size() >= PaintedFoliage::maxKinds)
	{
		document.Report("A scene has at most 16 kinds of painted plants");

		return false;
	}

	const std::string base = kind.name;

	for (unsigned int number = 2; std::ranges::any_of(kinds, [&](const auto& other) { return other->name == kind.name; }); number++)
		kind.name = std::format("{} {}", base, number);

	try
	{
		kind.Validate();
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		document.Report(exception.GetErrorString());

		return false;
	}

	if (name != nullptr)
		*name = kind.name;

	const std::shared_ptr<const FoliagePaintKind> shared = std::make_shared<FoliagePaintKind>(std::move(kind));

	return ChangePaint(document, [&](const std::shared_ptr<const PaintedFoliage>& paint, const TerrainTileData& tile)
		{
			std::shared_ptr<PaintedFoliage> next = paint != nullptr ? std::make_shared<PaintedFoliage>(*paint) : std::make_shared<PaintedFoliage>();

			// about a texel per metre
			if (paint == nullptr)
				next->resolution = static_cast<std::uint32_t>(std::clamp(std::lround(tile.size), 32l, static_cast<long>(PaintedFoliage::maxResolution)));

			next->entries.push_back({ shared, nullptr });

			return std::shared_ptr<const PaintedFoliage>(std::move(next));
		});
}

bool EditorTerrain::ChangeKind(EditorDocument& document, const std::string& name, FoliagePaintKind kind)
{
	// names are how tiles know that they have the same kind
	const std::vector<std::shared_ptr<const FoliagePaintKind>> kinds = GetKinds(document);

	if (kind.name.empty() || (kind.name != name && std::ranges::any_of(kinds, [&](const auto& other) { return other->name == kind.name; })))
		kind.name = name;

	try
	{
		kind.Validate();
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		document.Report(exception.GetErrorString());

		return false;
	}

	const std::shared_ptr<const FoliagePaintKind> shared = std::make_shared<FoliagePaintKind>(std::move(kind));

	return ChangePaint(document, [&](const std::shared_ptr<const PaintedFoliage>& paint, const TerrainTileData&)
		{
			const std::ptrdiff_t entry = paint != nullptr ? FindEntry(*paint, name) : -1;

			if (entry < 0)
				return paint;

			std::shared_ptr<PaintedFoliage> next = std::make_shared<PaintedFoliage>(*paint);
			next->entries[static_cast<size_t>(entry)].kind = shared;

			return std::shared_ptr<const PaintedFoliage>(std::move(next));
		});
}

bool EditorTerrain::RemoveKind(EditorDocument& document, const std::string& name)
{
	return ChangePaint(document, [&](const std::shared_ptr<const PaintedFoliage>& paint, const TerrainTileData&)
		{
			const std::ptrdiff_t entry = paint != nullptr ? FindEntry(*paint, name) : -1;

			if (entry < 0)
				return paint;

			std::shared_ptr<PaintedFoliage> next = std::make_shared<PaintedFoliage>(*paint);
			next->entries.erase(next->entries.begin() + entry);

			if (next->entries.empty())
				return std::shared_ptr<const PaintedFoliage>();

			return std::shared_ptr<const PaintedFoliage>(std::move(next));
		});
}

bool EditorTerrain::FillKind(EditorDocument& document, const std::string& name, bool isFull)
{
	return ChangePaint(document, [&](const std::shared_ptr<const PaintedFoliage>& paint, const TerrainTileData&)
		{
			const std::ptrdiff_t entry = paint != nullptr ? FindEntry(*paint, name) : -1;

			if (entry < 0 || (!isFull && paint->entries[static_cast<size_t>(entry)].density == nullptr))
				return paint;

			std::shared_ptr<PaintedFoliage> next = std::make_shared<PaintedFoliage>(*paint);
			next->entries[static_cast<size_t>(entry)].density = isFull
				? std::make_shared<const PaintedFoliage::Map>(size_t{ next->resolution } * next->resolution, std::uint8_t{ 255 }) : nullptr;

			return std::shared_ptr<const PaintedFoliage>(std::move(next));
		});
}

FoliagePaintKind EditorTerrain::MakeGrassKind()
{
	FoliagePaintKind kind;
	kind.name = "Grass";
	kind.vertices = Foliage::CreateGrassTuft(10, 0.45f, 0.045f, 0.22f);
	kind.density = 6.0f;
	kind.baseColor = { 0.12f, 0.24f, 0.05f };
	kind.tipColor = { 0.4f, 0.62f, 0.14f };
	kind.maxSlope = 35.0f;
	kind.layer = "Grass";
	kind.drawDistance = 80.0f;

	return kind;
}

FoliagePaintKind EditorTerrain::MakeFlowerKind()
{
	FoliagePaintKind kind;
	kind.name = "Flowers";
	kind.vertices = Foliage::CreateGrassTuft(6, 0.35f, 0.07f, 0.12f, 7);
	kind.density = 1.5f;
	kind.baseColor = { 0.05f, 0.16f, 0.02f };
	kind.tipColor = { 0.85f, 0.55f, 0.05f };
	kind.maxSlope = 30.0f;
	kind.drawDistance = 70.0f;

	return kind;
}

FoliagePaintKind EditorTerrain::MakePineKind()
{
	FoliagePaintKind kind;
	kind.name = "Pine";

	// a trunk and three cones of needles, the colour goes from brown at the foot to green
	AddRing(kind.vertices, 0.2f, 0.0f, 0.15f, 1.2f, 6);
	AddRing(kind.vertices, 1.6f, 1.0f, 0.0f, 3.2f, 9);
	AddRing(kind.vertices, 1.25f, 2.2f, 0.0f, 4.3f, 9);
	AddRing(kind.vertices, 0.85f, 3.4f, 0.0f, 5.4f, 9);

	kind.density = 0.08f;
	kind.minScale = 0.7f;
	kind.maxScale = 1.4f;
	kind.baseColor = { 0.24f, 0.15f, 0.07f };
	kind.tipColor = { 0.12f, 0.38f, 0.14f };
	kind.maxSlope = 35.0f;
	kind.drawDistance = 400.0f;

	return kind;
}

FoliagePaintKind EditorTerrain::MakeModelKind(const std::string& path)
{
	const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(path);

	FoliagePaintKind kind;
	kind.model = path;

	const size_t slash = path.find_last_of('/');
	const std::string file = path.substr(slash == std::string::npos ? 0 : slash + 1);
	kind.name = file.substr(0, file.find_last_of('.'));

	std::vector<DirectX::XMMATRIX> worlds;

	for (const ModelNodeData& node : model->nodes)
	{
		const DirectX::XMMATRIX local = DirectX::XMLoadFloat4x4(&node.transform);
		const DirectX::XMMATRIX world = node.parent == ModelNodeData::noParent ? local : local * worlds.at(node.parent);
		worlds.push_back(world);

		for (const std::uint32_t index : node.meshes)
		{
			const MeshData& mesh = model->meshes.at(index);

			THROW_INTERNAL_ERROR_IF("The model has too many triangles for a plant, which is drawn thousands of times",
				kind.vertices.size() + mesh.indices.size() > maxModelVertices);

			for (const std::uint32_t vertex : mesh.indices)
			{
				FoliageVertex& added = kind.vertices.emplace_back();
				DirectX::XMStoreFloat3(&added.position, DirectX::XMVector3TransformCoord(DirectX::XMLoadFloat3(&mesh.positions.at(vertex)), world));

				const DirectX::XMFLOAT3 normal = mesh.normals.empty() ? DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f } : mesh.normals.at(vertex);
				DirectX::XMStoreFloat3(&added.normal, DirectX::XMVector3Normalize(DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&normal), world)));
			}
		}
	}

	THROW_INTERNAL_ERROR_IF("The model has no triangles", kind.vertices.empty());

	// its lowest point stands on the ground
	float lowest = kind.vertices.front().position.y;

	for (const FoliageVertex& vertex : kind.vertices)
		lowest = (std::min)(lowest, vertex.position.y);

	for (FoliageVertex& vertex : kind.vertices)
		vertex.position.y -= lowest;

	kind.density = 0.1f;
	kind.baseColor = { 0.12f, 0.1f, 0.07f };
	kind.tipColor = { 0.2f, 0.25f, 0.1f };
	kind.drawDistance = 150.0f;

	return kind;
}
