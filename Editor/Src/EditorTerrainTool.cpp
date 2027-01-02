#include "EditorTerrainTool.h"

#include "EditorTerrain.h"
#include "EditorViewport.h"

#include "Scene/PaintedFoliageSystem.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/PaintedFoliageComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainQueries.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float raiseSpeed = 8.0f; // metres a second at full strength
	constexpr float blendRate = 12.0f; // of smooth and flatten, per second
	constexpr float paintRate = 6.0f;
	constexpr float foliageRate = 4.0f;
	constexpr unsigned int maxDabsPerFrame = 12; // what a hitch leaves out is lost
	constexpr float maxRayDistance = 4000.0f;
	constexpr float standAbove = 0.4f; // something this far above the ground still stands on it
	constexpr float standBelow = 1.5f; // or is sunk into it

	// height of the bottom of an entity and what is below it: of its meshes, else its position
	float GetBottom(const Scene& scene, Entity entity, float position)
	{
		const Registry& registry = scene.GetRegistry();
		float bottom = position;
		bool hasMesh = false;
		std::vector<Entity> open = { entity };

		while (!open.empty())
		{
			const Entity current = open.back();
			open.pop_back();

			const std::vector<Entity>& children = registry.Get<HierarchyComponent>(current).children;
			open.insert(open.end(), children.begin(), children.end());

			const MeshComponent* mesh = registry.TryGet<MeshComponent>(current);

			if (mesh == nullptr || !mesh->initialized || mesh->sceneIndex >= scene.GetWorldBounds().size())
				continue;

			const BoundingBox& bounds = scene.GetWorldBounds()[mesh->sceneIndex];

			if (bounds.min.x > bounds.max.x)
				continue;

			bottom = hasMesh ? (std::min)(bottom, bounds.min.y) : bounds.min.y;
			hasMesh = true;
		}

		return bottom;
	}
}

bool EditorTerrainTool::IsActive() const
{
	return tool != TerrainTool::None;
}

bool EditorTerrainTool::IsStroking() const
{
	return m_isStroking;
}

void EditorTerrainTool::Toggle(EditorDocument& document, TerrainTool next)
{
	Finish(document);
	tool = tool == next ? TerrainTool::None : next;

	if (tool == TerrainTool::None)
		m_hit.reset();
}

std::optional<DirectX::XMFLOAT3> EditorTerrainTool::GetHit() const
{
	return m_hit;
}

std::optional<float> EditorTerrainTool::GetGroundHeight(const EditorDocument& document, float x, float z) const
{
	const Scene& scene = document.GetScene();
	const Entity entity = EditorTerrain::FindTileAt(document, x, z);

	if (entity.IsNull())
		return std::nullopt;

	const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(scene, entity);
	const auto found = m_before.find(scene.GetRegistry().Get<IdComponent>(entity).id);
	const TerrainTileData& tile = found != m_before.end() ? *found->second.tile : *scene.GetRegistry().Get<TerrainComponent>(entity).tile;

	const std::optional<float> height = TerrainQueries::GetHeight(tile, x - position.x, z - position.z);

	return height ? std::optional<float>(position.y + *height) : std::nullopt;
}

std::optional<DirectX::XMFLOAT3> EditorTerrainTool::FindGround(const EditorDocument& document, const PickRay& ray) const
{
	const Scene& scene = document.GetScene();

	struct Tile
	{
		const TerrainTileData* data;
		DirectX::XMFLOAT3 position;
	};

	std::vector<Tile> tiles;
	float cell = 0.0f;

	for (const Entity entity : EditorTerrain::GetTiles(document))
	{
		const auto found = m_before.find(scene.GetRegistry().Get<IdComponent>(entity).id);
		const TerrainTileData* data = found != m_before.end() ? found->second.tile.get() : scene.GetRegistry().Get<TerrainComponent>(entity).tile.get();

		tiles.push_back({ data, EditorTerrain::GetPosition(scene, entity) });
		cell = cell == 0.0f ? data->GetCellSize() : (std::min)(cell, data->GetCellSize());
	}

	if (tiles.empty())
		return std::nullopt;

	const auto at = [&](float distance)
		{
			return DirectX::XMFLOAT3{ ray.origin.x + ray.direction.x * distance, ray.origin.y + ray.direction.y * distance, ray.origin.z + ray.direction.z * distance };
		};

	// how far the point is above the ground, nothing beside all tiles
	const auto above = [&](DirectX::XMFLOAT3 point) -> std::optional<float>
		{
			for (const Tile& tile : tiles)
				if (const std::optional<float> height = TerrainQueries::GetHeight(*tile.data, point.x - tile.position.x, point.z - tile.position.z))
					return point.y - tile.position.y - *height;

			return std::nullopt;
		};

	float last = 0.0f;
	bool wasAbove = false;

	for (float distance = 0.0f; distance < maxRayDistance; distance += (std::max)(cell * 0.5f, distance * 0.004f))
	{
		const std::optional<float> height = above(at(distance));

		if (height && *height <= 0.0f && wasAbove)
		{
			float low = last;
			float high = distance;

			for (int i = 0; i < 24; i++)
			{
				const float middle = (low + high) * 0.5f;

				(above(at(middle)).value_or(1.0f) > 0.0f ? low : high) = middle;
			}

			DirectX::XMFLOAT3 result = at(high);
			result.y -= above(result).value_or(0.0f);

			return result;
		}

		wasAbove = height && *height > 0.0f;
		last = distance;
	}

	return std::nullopt;
}

void EditorTerrainTool::Update(EditorDocument& document, const ScreenView& view, const BrushInput& input)
{
	if (!IsActive())
		return;

	if (m_isStroking && input.isCancelled)
	{
		Cancel(document);
		return;
	}

	m_hit = input.isFree || m_isStroking ? FindGround(document, ScenePicking::GetRay(view, input.point)) : std::nullopt;

	if (!m_isStroking)
	{
		if (!input.isPressed || !m_hit)
			return;

		Start(document, *m_hit, input.isInverted);
	}
	else if (input.isDown)
	{
		const double previous = m_elapsed;
		m_elapsed += input.deltaTime;

		const DirectX::XMFLOAT3 from = m_point;
		const DirectX::XMFLOAT3 to = m_hit.value_or(m_point);
		const std::uint64_t due = 1 + static_cast<std::uint64_t>(m_elapsed / dabInterval + 1e-3);

		for (unsigned int i = 0; i < maxDabsPerFrame && m_dabs < due; i++)
		{
			// where the mouse was at the time of the dab
			const float part = m_elapsed > previous
				? static_cast<float>(std::clamp((static_cast<double>(m_dabs) * dabInterval - previous) / (m_elapsed - previous), 0.0, 1.0)) : 1.0f;

			Dab(document, { from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part }, m_isInverted);
		}

		m_dabs = (std::max)(m_dabs, due);
		m_point = to;
	}

	if (m_isStroking && !input.isDown)
		Finish(document);
}

void EditorTerrainTool::Start(EditorDocument& document, DirectX::XMFLOAT3 point, bool isInverted)
{
	m_isStroking = true;
	m_isInverted = isInverted;
	m_elapsed = 0.0;
	m_dabs = 0;
	m_point = point;
	m_flattenHeight = brush.usesFixedHeight ? brush.fixedHeight : point.y;
	m_before.clear();
	m_objects.clear();

	Dab(document, point, isInverted);
}

void EditorTerrainTool::Keep(EditorDocument& document, const TerrainBrush& area)
{
	Scene& scene = document.GetScene();

	for (const Entity entity : EditorTerrain::GetTiles(document))
	{
		const std::uint64_t id = scene.GetRegistry().Get<IdComponent>(entity).id;

		if (m_before.contains(id))
			continue;

		const TerrainComponent& terrain = scene.GetRegistry().Get<TerrainComponent>(entity);
		const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(scene, entity);
		const float reach = area.radius + 2.0f * terrain.tile->GetCellSize();

		if (position.x > area.position.x + reach || position.x + terrain.tile->size < area.position.x - reach
			|| position.z > area.position.y + reach || position.z + terrain.tile->size < area.position.y - reach)
			continue;

		Before before;

		// a tile of the entity changes under the brush, a shared one is copied by the first change
		if (terrain.editable != nullptr && terrain.editable == terrain.tile)
		{
			std::shared_ptr<TerrainTileData> copy = std::make_shared<TerrainTileData>(*terrain.tile);
			copy->changes = {};
			before.tile = std::move(copy);
		}
		else
		{
			// undo gives it back, so that tiles and assets which were shared stay shared in the file
			before.tile = terrain.tile;
			before.original = terrain.tile;
		}

		if (const PaintedFoliageComponent* component = scene.GetRegistry().TryGet<PaintedFoliageComponent>(entity))
			before.paint = component->paint;

		m_before.emplace(id, std::move(before));
	}
}

void EditorTerrainTool::FindObjects(EditorDocument& document, const TerrainBrush& area)
{
	Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();

	for (const Entity entity : scene.GetRootEntities())
	{
		if (!document.IsListed(entity) || registry.Has<TerrainComponent>(entity))
			continue;

		const std::uint64_t id = registry.Get<IdComponent>(entity).id;

		if (m_objects.contains(id))
			continue;

		const DirectX::XMFLOAT3 position = registry.Get<TransformComponent>(entity).GetPosition();

		if (std::hypot(position.x - area.position.x, position.z - area.position.y) >= area.radius)
			continue;

		// asked once, before the brush has changed the ground below it
		Object object;
		object.before = position;

		if (const std::optional<float> ground = GetGroundHeight(document, position.x, position.z))
		{
			object.offset = position.y - *ground;
			const float gap = GetBottom(scene, entity, position.y) - *ground;
			object.stands = gap <= standAbove && gap >= -standBelow;
		}

		m_objects.emplace(id, object);
	}
}

void EditorTerrainTool::MoveObjects(EditorDocument& document)
{
	Scene& scene = document.GetScene();

	for (const auto& [id, object] : m_objects)
	{
		const Entity entity = document.Find(id);

		if (!object.stands || entity.IsNull())
			continue;

		const Entity tile = EditorTerrain::FindTileAt(document, object.before.x, object.before.z);

		if (tile.IsNull())
			continue;

		const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(scene, tile);
		const std::optional<float> height = TerrainQueries::GetHeight(*scene.GetRegistry().Get<TerrainComponent>(tile).tile,
			object.before.x - position.x, object.before.z - position.z);

		if (!height)
			continue;

		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);
		const float y = position.y + *height + object.offset;

		if (transform.GetPosition().y != y)
			transform.SetPosition({ object.before.x, y, object.before.z });
	}

	scene.MoveBodiesToEntities();
}

void EditorTerrainTool::Dab(EditorDocument& document, DirectX::XMFLOAT3 point, bool isInverted)
{
	Scene& scene = document.GetScene();
	const float step = static_cast<float>(dabInterval);
	const float strength = std::clamp(brush.strength, 0.0f, 1.0f);
	const float blend = 1.0f - std::exp(-strength * blendRate * step);

	TerrainBrush area;
	area.position = { point.x, point.z };
	area.radius = std::clamp(brush.radius, EditorBrushSettings::minRadius, EditorBrushSettings::maxRadius);
	area.softness = std::clamp(brush.softness, 0.0f, 1.0f);

	Keep(document, area);
	m_dabs++;

	const bool changesHeights = tool == TerrainTool::Raise || tool == TerrainTool::Smooth || tool == TerrainTool::Flatten;

	if (brush.movesObjects && changesHeights)
		FindObjects(document, area);

	try
	{
		switch (tool)
		{
			case TerrainTool::Raise:
				TerrainEditing::Raise(scene, area, (isInverted ? -1.0f : 1.0f) * strength * raiseSpeed * step);
				break;
			case TerrainTool::Smooth:
				TerrainEditing::Smooth(scene, area, blend);
				break;
			case TerrainTool::Flatten:
				TerrainEditing::Flatten(scene, area, m_flattenHeight, blend);
				break;
			case TerrainTool::Hole:
				TerrainEditing::SetHole(scene, area, !isInverted);
				break;
			case TerrainTool::Paint:
				TerrainEditing::Paint(scene, area, isInverted ? 0 : brush.layer, strength * paintRate * step);
				break;
			case TerrainTool::Foliage:
				if (!brush.kind.empty())
					PaintedFoliageSystem::Paint(scene, area, brush.kind, (isInverted ? -1.0f : 1.0f) * strength * foliageRate * step);
				break;
			case TerrainTool::None:
			default:
				break;
		}
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		document.Report(exception.GetErrorString());
	}

	if (!m_objects.empty())
		MoveObjects(document);

	TerrainEditing::ApplyChanges(scene);
}

void EditorTerrainTool::Finish(EditorDocument& document)
{
	if (!m_isStroking)
		return;

	m_isStroking = false;

	Scene& scene = document.GetScene();
	std::vector<EditorStrokeCommand::Tile> tiles;
	std::vector<EditorStrokeCommand::Move> moves;

	for (const auto& [id, before] : m_before)
	{
		const Entity entity = document.Find(id);

		if (entity.IsNull())
			continue;

		EditorStrokeCommand::Tile tile;
		tile.id = id;

		const std::shared_ptr<const TerrainTileData>& now = scene.GetRegistry().Get<TerrainComponent>(entity).tile;

		if (now != before.tile)
		{
			tile.delta = EditorTerrainDelta(*before.tile, *now);
			tile.original = before.original;
		}

		tile.paintBefore = before.paint;

		if (const PaintedFoliageComponent* component = scene.GetRegistry().TryGet<PaintedFoliageComponent>(entity))
			tile.paintAfter = component->paint;

		if (!tile.delta.IsEmpty() || tile.paintBefore != tile.paintAfter)
			tiles.push_back(std::move(tile));
	}

	for (const auto& [id, object] : m_objects)
		if (const Entity entity = document.Find(id); !entity.IsNull())
		{
			const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(entity).GetPosition();

			if (position.y != object.before.y)
				moves.push_back({ id, object.before, position });
		}

	m_before.clear();
	m_objects.clear();

	if (!tiles.empty() || !moves.empty())
		document.Execute(std::make_unique<EditorStrokeCommand>(std::move(tiles), std::move(moves)));
}

void EditorTerrainTool::Cancel(EditorDocument& document)
{
	if (!m_isStroking)
		return;

	const std::uint64_t revision = document.GetRevision();

	Finish(document);

	if (document.GetRevision() != revision)
		document.DiscardStep();
}

void EditorTerrainTool::Reset()
{
	m_isStroking = false;
	m_before.clear();
	m_objects.clear();
	m_hit.reset();
}
