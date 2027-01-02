#include "EditorRegions.h"

#include "EditorWorld.h"
#include "Assets/AssetFile.h"
#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TerrainLockedComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainEditing.h"
#include "Terrain/TerrainQueries.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

namespace
{
	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	std::vector<std::byte> ReadFile(const std::filesystem::path& path)
	{
		return AssetFile::Read(path, AssetType::Scene, SceneFile::version);
	}

	void WriteFile(const std::filesystem::path& path, std::span<const std::byte> content)
	{
		AssetFile::Write(path, AssetType::Scene, SceneFile::version, content);
	}

	// for a scene which is only loaded to be changed and saved again: without what is only for drawing
	SceneLoadContext MakeFileContext(const SceneLoadContext& context)
	{
		SceneLoadContext result = context;
		result.graphics = nullptr;
		result.isAdditive = false;
		result.keepsUnknownComponents = true;

		return result;
	}

	// into an empty scene, throws if saving it again would not give the same
	std::vector<std::byte> LoadWhole(Scene& scene, const std::filesystem::path& path, const SceneLoadContext& context)
	{
		std::vector<std::byte> content = ReadFile(path);
		const SceneLoadResult result = SceneFile::Load(scene, content, context);
		const SceneSaveResult saved = SceneFile::Save(scene, context.assets);

		if (saved.data != content)
		{
			const std::string reason = !result.issues.empty() ? result.issues.front() : !saved.issues.empty() ? saved.issues.front()
				: "an older version wrote it: open and save that region once";

			THROW_INTERNAL_ERROR(std::format("{} can't be changed without losing a part of it: {}", ToText(path), reason).c_str());
		}

		return content;
	}

	const TerrainComponent* FindTerrain(const Registry& registry, Entity entity)
	{
		const TerrainComponent* terrain = registry.TryGet<TerrainComponent>(entity);

		return terrain != nullptr && terrain->tile != nullptr ? terrain : nullptr;
	}

	// where the tile lies, as TerrainEditing takes it: rotation and scale don't count
	DirectX::XMFLOAT3 GetCorner(const Registry& registry, Entity entity)
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMStoreFloat3(&position, EditorWorld::Get(registry, entity).r[3]);

		return position;
	}

	GridRect GetEdgeRect(std::uint32_t samples, TerrainEdge edge)
	{
		switch (edge)
		{
			case TerrainEdge::LowX:
				return { 0, 0, 1, samples };
			case TerrainEdge::HighX:
				return { samples - 1, 0, 1, samples };
			case TerrainEdge::LowZ:
				return { 0, 0, samples, 1 };
			default:
				return { 0, samples - 1, samples, 1 };
		}
	}

	TerrainEdge GetOpposite(TerrainEdge edge)
	{
		switch (edge)
		{
			case TerrainEdge::LowX:
				return TerrainEdge::HighX;
			case TerrainEdge::HighX:
				return TerrainEdge::LowX;
			case TerrainEdge::LowZ:
				return TerrainEdge::HighZ;
			default:
				return TerrainEdge::LowZ;
		}
	}

	// heights of the world along the edge
	std::vector<float> GetEdgeHeights(const TerrainTileData& tile, float base, TerrainEdge edge)
	{
		const GridRect rect = GetEdgeRect(tile.heightSamples, edge);
		std::vector<float> heights;
		heights.reserve(static_cast<size_t>(rect.width) * rect.depth);

		for (std::uint32_t z = rect.z; z < rect.z + rect.depth; z++)
			for (std::uint32_t x = rect.x; x < rect.x + rect.width; x++)
				heights.push_back(base + tile.GetSampleHeight(x, z));

		return heights;
	}
}

DirectX::XMFLOAT2 EditorRegions::Square::GetMiddle() const
{
	return { (low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f };
}

EditorRegions::Square EditorRegions::GetSquare(const WorldDescription& world, WorldRegionCoordinates region)
{
	const DirectX::XMFLOAT2 low = { world.origin.x + world.regionSize * static_cast<float>(region.x),
		world.origin.y + world.regionSize * static_cast<float>(region.z) };

	return { low, { low.x + world.regionSize, low.y + world.regionSize } };
}

WorldRegionCoordinates EditorRegions::GetCoordinates(const WorldDescription& world, float x, float z)
{
	const auto get = [&world](float value, float origin)
		{
			constexpr double limit = 1 << 30;

			return static_cast<int>(std::clamp(std::floor((static_cast<double>(value) - origin) / world.regionSize), -limit, limit));
		};

	return { get(x, world.origin.x), get(z, world.origin.y) };
}

void EditorRegions::CreateScene(const std::filesystem::path& path, const SceneEnvironment& environment, const PostProcessSettings& postProcess)
{
	Scene scene;
	scene.GetEnvironment() = environment;
	scene.GetPostProcess() = postProcess;

	std::filesystem::create_directories(path.parent_path());
	SceneFile::SaveToFile(scene, path);
}

void EditorRegions::CopyScene(const std::filesystem::path& source, const std::filesystem::path& target, DirectX::XMFLOAT3 offset,
	const SceneLoadContext& context)
{
	const SceneLoadContext load = MakeFileContext(context);

	Scene scene;
	LoadWhole(scene, source, load);

	Registry& registry = scene.GetRegistry();
	const std::vector<Entity> roots = scene.GetRootEntities();

	for (const Entity root : roots)
	{
		TransformComponent& transform = registry.Get<TransformComponent>(root);
		const DirectX::XMFLOAT3 position = transform.GetPosition();

		transform.SetPosition({ position.x + offset.x, position.y + offset.y, position.z + offset.z });
	}

	// fields hold places of the world
	registry.ForEach<FoliageComponent>([&](Entity, FoliageComponent& foliage)
		{
			if (foliage.field == nullptr)
				return;

			std::shared_ptr<FoliageField> field = std::make_shared<FoliageField>(*foliage.field);

			for (FoliageInstance& instance : field->instances)
				instance.position = { instance.position.x + offset.x, instance.position.y + offset.y, instance.position.z + offset.z };

			for (FoliageCell& cell : field->cells)
				cell.bounds = cell.bounds + offset;

			foliage.field = std::move(field);
		});

	std::filesystem::create_directories(target.parent_path());
	SceneFile::SaveToFile(scene, target, load.assets);
}

DirectX::XMFLOAT3 EditorRegions::GetPlace(const Scene& scene, Entity entity)
{
	const Registry& registry = scene.GetRegistry();
	DirectX::XMFLOAT3 position = GetCorner(registry, entity);

	if (const TerrainComponent* terrain = FindTerrain(registry, entity))
	{
		position.x += terrain->tile->size * 0.5f;
		position.z += terrain->tile->size * 0.5f;
	}
	else if (const FoliageComponent* foliage = registry.TryGet<FoliageComponent>(entity); foliage != nullptr && foliage->field != nullptr
		&& !foliage->field->cells.empty())
	{
		DirectX::XMFLOAT3 sum = {};

		for (const FoliageCell& cell : foliage->field->cells)
			sum = { sum.x + (cell.bounds.min.x + cell.bounds.max.x) * 0.5f, sum.y + (cell.bounds.min.y + cell.bounds.max.y) * 0.5f,
				sum.z + (cell.bounds.min.z + cell.bounds.max.z) * 0.5f };

		const float count = static_cast<float>(foliage->field->cells.size());
		position = { sum.x / count, sum.y / count, sum.z / count };
	}

	return position;
}

std::vector<EditorRegions::Outside> EditorRegions::FindOutside(EditorDocument& document, const WorldDescription& world,
	WorldRegionCoordinates region)
{
	Scene& scene = document.GetScene();
	const Registry& registry = scene.GetRegistry();
	std::vector<Outside> result;

	for (const Entity entity : scene.GetRootEntities())
	{
		if (!document.IsListed(entity) || registry.Has<DirectionalLightComponent>(entity))
			continue;

		const DirectX::XMFLOAT3 place = GetPlace(scene, entity);
		const WorldRegionCoordinates found = GetCoordinates(world, place.x, place.z);

		if (found != region)
			result.push_back({ registry.Get<IdComponent>(entity).id, found });
	}

	return result;
}

std::vector<EditorRegions::Seam> EditorRegions::FindSeams(const EditorDocument& document, float tolerance)
{
	Scene& scene = const_cast<Scene&>(document.GetScene());
	Registry& registry = scene.GetRegistry();

	std::vector<Entity> open;
	std::vector<Entity> neighbours;

	registry.ForEach<TerrainComponent>([&](Entity entity, const TerrainComponent& terrain)
		{
			if (terrain.tile == nullptr || !scene.IsAlive(entity))
				return;

			if (document.IsListed(entity))
				open.push_back(entity);
			else if (registry.Has<TerrainLockedComponent>(entity))
				neighbours.push_back(entity);
		});

	std::vector<Seam> seams;

	for (const Entity entity : open)
		for (const Entity neighbour : neighbours)
		{
			const TerrainTileData& tile = *registry.Get<TerrainComponent>(entity).tile;
			const TerrainTileData& other = *registry.Get<TerrainComponent>(neighbour).tile;
			const DirectX::XMFLOAT3 first = GetCorner(registry, entity);
			const DirectX::XMFLOAT3 second = GetCorner(registry, neighbour);

			const float x = second.x - first.x;
			const float z = second.z - first.z;
			const float tolerated = tile.GetCellSize() * 0.01f;

			Seam seam;

			if (std::abs(z) < tolerated && std::abs(x - tile.size) < tolerated)
				seam.edge = TerrainEdge::HighX;
			else if (std::abs(z) < tolerated && std::abs(x + other.size) < tolerated)
				seam.edge = TerrainEdge::LowX;
			else if (std::abs(x) < tolerated && std::abs(z - tile.size) < tolerated)
				seam.edge = TerrainEdge::HighZ;
			else if (std::abs(x) < tolerated && std::abs(z + other.size) < tolerated)
				seam.edge = TerrainEdge::LowZ;
			else
				continue;

			seam.id = registry.Get<IdComponent>(entity).id;
			seam.neighbour = neighbour;
			seam.isSameGrid = tile.size == other.size && tile.heightSamples == other.heightSamples;

			if (seam.isSameGrid)
			{
				const std::vector<float> mine = GetEdgeHeights(tile, first.y, seam.edge);
				const std::vector<float> theirs = GetEdgeHeights(other, second.y, GetOpposite(seam.edge));

				for (size_t i = 0; i < mine.size(); i++)
					seam.difference = (std::max)(seam.difference, std::abs(mine[i] - theirs[i]));

				// heights are stored in steps
				const float step = (std::max)(tile.heightRange, other.heightRange) / TerrainTileData::maxStoredHeight;

				if (seam.difference <= (std::max)(tolerance, step))
					continue;
			}

			seams.push_back(seam);
		}

	std::ranges::sort(seams, {}, [](const Seam& seam) { return std::pair(seam.id, static_cast<int>(seam.edge)); });

	return seams;
}

std::optional<float> EditorRegions::GetGroundHeight(const EditorDocument& document, float x, float z)
{
	Scene& scene = const_cast<Scene&>(document.GetScene());
	const Registry& registry = scene.GetRegistry();

	std::optional<float> listed;
	std::optional<float> other;

	scene.GetRegistry().ForEach<TerrainComponent>([&](Entity entity, const TerrainComponent& terrain)
		{
			if (terrain.tile == nullptr || !scene.IsAlive(entity))
				return;

			const DirectX::XMFLOAT3 corner = GetCorner(registry, entity);

			if (const std::optional<float> height = TerrainQueries::GetHeight(*terrain.tile, x - corner.x, z - corner.z))
				(document.IsListed(entity) ? listed : other) = corner.y + *height;
		});

	return listed ? listed : other;
}

EditorTakeEdgeCommand::EditorTakeEdgeCommand(const EditorDocument& document, const EditorRegions::Seam& seam)
	:
	m_id(seam.id)
{
	const Registry& registry = document.GetScene().GetRegistry();
	const Entity entity = document.Find(seam.id);

	if (!seam.isSameGrid || entity.IsNull() || !document.GetScene().IsAlive(seam.neighbour))
		return;

	const TerrainTileData& tile = *registry.Get<TerrainComponent>(entity).tile;
	const TerrainTileData& neighbour = *registry.Get<TerrainComponent>(seam.neighbour).tile;
	const float base = GetCorner(registry, entity).y;

	m_samples = GetEdgeRect(tile.heightSamples, seam.edge);
	m_before = GetEdgeHeights(tile, 0.0f, seam.edge);
	m_after = GetEdgeHeights(neighbour, GetCorner(registry, seam.neighbour).y - base, GetOpposite(seam.edge));

	m_isClamped = std::ranges::any_of(m_after, [&tile](float height)
		{
			return height < tile.lowestHeight - 0.01f || height > tile.lowestHeight + tile.heightRange + 0.01f;
		});
}

bool EditorTakeEdgeCommand::Do(EditorContext& context)
{
	if (m_after.empty() || context.find(m_id).IsNull())
		return false;

	if (m_isClamped)
		context.issues.push_back("Some heights of the neighbour are outside of the range of this tile, they were cut off");

	Set(context, m_after);

	return true;
}

void EditorTakeEdgeCommand::Undo(EditorContext& context)
{
	Set(context, m_before);
}

void EditorTakeEdgeCommand::Set(EditorContext& context, const std::vector<float>& heights)
{
	if (const Entity entity = context.find(m_id); !entity.IsNull())
		TerrainEditing::SetHeights(context.scene, entity, m_samples, heights);
}

size_t EditorTakeEdgeCommand::GetSize() const
{
	return sizeof(*this) + (m_before.size() + m_after.size()) * sizeof(float);
}

namespace
{
	// the objects leave the open region, so what the other file can't take would be gone
	void CheckNothingLost(const std::vector<std::string>& issues)
	{
		if (!issues.empty())
		{
			THROW_INTERNAL_ERROR(std::format("a part of them would be lost: {}", issues.front()).c_str());
		}
	}
}

EditorMoveToRegionCommand::EditorMoveToRegionCommand(std::vector<Target> targets)
{
	for (Target& target : targets)
		if (!target.ids.empty())
			m_files.push_back({ std::move(target) });
}

bool EditorMoveToRegionCommand::Do(EditorContext& context)
{
	const SceneLoadContext load = MakeFileContext(context.load);
	std::vector<Entity> moved;
	size_t written = 0;

	try
	{
		// all are made ready before a file or the open scene is changed
		for (Written& file : m_files)
		{
			std::vector<Entity> entities;

			for (const std::uint64_t id : file.target.ids)
				if (const Entity entity = context.find(id); !entity.IsNull())
					entities.push_back(entity);

			file.fragment = SceneFragment::Capture(context.scene, entities, load.assets);

			CheckNothingLost(file.fragment->GetIssues());

			Scene scene;
			file.before = LoadWhole(scene, file.target.scene, load);

			// with their ids if those are free there, else as new ones
			std::unordered_set<std::uint64_t> taken;

			scene.GetRegistry().ForEach<IdComponent>([&](Entity, const IdComponent& id) { taken.insert(id.id); });

			std::vector<Entity> open = entities;
			bool isFree = true;

			while (!open.empty())
			{
				const Entity entity = open.back();
				open.pop_back();

				isFree = isFree && !taken.contains(context.scene.GetRegistry().Get<IdComponent>(entity).id);

				const std::vector<Entity>& children = context.scene.GetRegistry().Get<HierarchyComponent>(entity).children;
				open.insert(open.end(), children.begin(), children.end());
			}

			const SceneLoadResult result = isFree ? file.fragment->Restore(scene, load) : file.fragment->Duplicate(scene, load);

			CheckNothingLost(result.issues);

			file.after = SceneFile::Save(scene, load.assets).data;
			moved.insert(moved.end(), entities.begin(), entities.end());
		}

		for (; written < m_files.size(); written++)
			WriteFile(m_files[written].target.scene, m_files[written].after);
	}
	catch (...)
	{
		// what was written already goes back, the objects stay
		for (size_t i = 0; i < written; i++)
			WriteFile(m_files[i].target.scene, m_files[i].before);

		std::string reason = "unknown error";

		try
		{
			throw;
		}
		catch (const ErrorHandler::Exception& exception)
		{
			reason = exception.what();
		}
		catch (const std::exception& exception)
		{
			reason = exception.what();
		}

		context.issues.push_back(std::format("Nothing was moved: {}", reason));

		return false;
	}

	for (const Entity entity : moved)
		context.scene.DestroyEntity(entity);

	return !moved.empty();
}

void EditorMoveToRegionCommand::Undo(EditorContext& context)
{
	for (Written& file : m_files)
	{
		bool isUnchanged = false;

		try
		{
			isUnchanged = ReadFile(file.target.scene) == file.after;

			if (isUnchanged)
				WriteFile(file.target.scene, file.before);
		}
		catch (const ErrorHandler::Exception& exception)
		{
			context.issues.push_back(exception.what());
			isUnchanged = false;
		}

		if (!isUnchanged)
			context.issues.push_back(std::format("{} was changed since the objects were moved there: they are back here, and still there",
				ToText(file.target.scene)));

		for (const std::string& issue : file.fragment->Restore(context.scene, context.load).issues)
			context.issues.push_back(issue);
	}
}

size_t EditorMoveToRegionCommand::GetSize() const
{
	size_t size = sizeof(*this);

	for (const Written& file : m_files)
		size += file.before.size() + file.after.size() + (file.fragment ? file.fragment->GetSize() : 0);

	return size;
}
