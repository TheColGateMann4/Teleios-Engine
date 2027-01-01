#include "WorldStreaming.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneFile.h"
#include "System/JobSystem.h"

#include "Components/HierarchyComponent.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
	std::uint64_t GetKey(int x, int z)
	{
		return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(z);
	}

	int ToCoordinate(double value)
	{
		// far outside of any world, and safe to convert and to count with
		constexpr double limit = 1 << 30;

		return static_cast<int>(std::clamp(std::floor(value), -limit, limit));
	}

	// loading and unloading are not possible while one of them runs, such as from a callback
	class BusyScope
	{
	public:
		BusyScope(bool& isBusy)
			:
			m_isBusy(isBusy)
		{
			THROW_OBJECT_STATE_ERROR_IF("World streaming can't load or unload from its own callbacks", m_isBusy);
			m_isBusy = true;
		}

		~BusyScope()
		{
			m_isBusy = false;
		}

		BusyScope(const BusyScope&) = delete;
		BusyScope& operator=(const BusyScope&) = delete;

	private:
		bool& m_isBusy;
	};
}

WorldStreaming::WorldStreaming(const WorldDescription& description, JobSystem& jobs, Scene& scene, const SceneLoadContext& context,
	const WorldStreamingOptions& options)
	:
	m_jobs(jobs),
	m_scene(scene),
	m_context(context),
	m_options(options),
	m_regionSize(description.regionSize),
	m_origin(description.origin)
{
	CheckWorldDescription(description);

	SetRadii(options.loadRadius, options.unloadRadius);

	THROW_INTERNAL_ERROR_IF("World streaming: at least one region has to be prepared at once", options.preparedAtOnce == 0);
	THROW_INTERNAL_ERROR_IF("World streaming: the time for creating has to be a number of at least 0",
		!(options.createMilliseconds >= 0.0f));

	m_context.isAdditive = true;

	m_regions.reserve(description.regions.size());

	for (const WorldRegionDescription& region : description.regions)
	{
		m_byCoordinates.emplace(GetKey(region.x, region.z), m_regions.size());

		Region& added = m_regions.emplace_back();
		added.coordinates = { region.x, region.z };
		added.scene = region.scene.GetId();
	}
}

WorldStreaming::~WorldStreaming()
{
	if (m_creating == SIZE_MAX)
		return;

	Region& region = m_regions[m_creating];

	region.creation.reset();
	EndCreation(region);
}

void WorldStreaming::SetRadii(float loadRadius, float unloadRadius)
{
	THROW_INTERNAL_ERROR_IF("World streaming: the load radius has to be a number of at least 0",
		!std::isfinite(loadRadius) || loadRadius < 0.0f);
	THROW_INTERNAL_ERROR_IF("World streaming: the unload radius has to be larger than the load radius",
		!std::isfinite(unloadRadius) || unloadRadius <= loadRadius);

	m_options.loadRadius = loadRadius;
	m_options.unloadRadius = unloadRadius;
}

void WorldStreaming::SetPoints(std::span<const DirectX::XMFLOAT3> points)
{
	for (const DirectX::XMFLOAT3& point : points)
	{
		THROW_INTERNAL_ERROR_IF("World streaming: a point is not finite", !std::isfinite(point.x) || !std::isfinite(point.z));
	}

	m_points.assign(points.begin(), points.end());
}

void WorldStreaming::Update()
{
	const BusyScope busy(m_isBusy);

	DropUnwanted();

	const size_t unload = FindRegionToUnload();
	// one region after the other, so that a half created one isn't left waiting
	const size_t create = m_creating != SIZE_MAX ? m_creating : FindRegionToCreate();

	if (create != SIZE_MAX && (unload == SIZE_MAX || !m_wasCreatedLast))
	{
		m_wasCreatedLast = true;
		Create(create, m_options.createMilliseconds);
	}
	else if (unload != SIZE_MAX)
	{
		m_wasCreatedLast = false;
		Unload(unload);
	}

	size_t preparing = static_cast<size_t>(std::ranges::count_if(m_active,
		[this](size_t index) { return m_regions[index].state == WorldRegionState::Preparing; }));

	if (preparing >= m_options.preparedAtOnce)
		return;

	for (const NearRegion& candidate : FindNear(m_options.loadRadius))
	{
		if (m_regions[candidate.index].state != WorldRegionState::Unloaded)
			continue;

		StartPreparation(candidate.index, JobPriority::Background);

		if (++preparing >= m_options.preparedAtOnce)
			break;
	}
}

void WorldStreaming::LoadNow()
{
	const BusyScope busy(m_isBusy);

	DropUnwanted();

	for (size_t index = FindRegionToUnload(); index != SIZE_MAX; index = FindRegionToUnload())
		Unload(index);

	const std::vector<NearRegion> wanted = FindNear(m_options.loadRadius);
	constexpr double noLimit = std::numeric_limits<double>::infinity();

	// there is only one creation at a time
	if (m_creating != SIZE_MAX)
		Create(m_creating, noLimit);

	// all at once, so that their jobs run side by side
	for (const NearRegion& candidate : wanted)
		if (m_regions[candidate.index].state == WorldRegionState::Unloaded)
			StartPreparation(candidate.index, JobPriority::Normal);

	for (const NearRegion& candidate : wanted)
		if (m_regions[candidate.index].state == WorldRegionState::Preparing)
		{
			m_regions[candidate.index].preparation.Wait();
			Create(candidate.index, noLimit);
		}

	// meshes of regions which were created before can still be waiting
	m_scene.InitializeAllNewMeshesAtOnce();
}

void WorldStreaming::UnloadAll()
{
	const BusyScope busy(m_isBusy);

	// copy, since the states change
	for (const size_t index : std::vector<size_t>(m_active))
	{
		if (m_regions[index].state == WorldRegionState::Loaded)
			Unload(index);
		else
			SetState(index, WorldRegionState::Unloaded);
	}
}

bool WorldStreaming::Release(Entity entity)
{
	if (!m_scene.IsAlive(entity))
		return false;

	const Registry& registry = m_scene.GetRegistry();

	if (const Entity parent = registry.Get<HierarchyComponent>(entity).parent; !parent.IsNull())
		for (const size_t index : m_active)
		{
			const std::vector<Entity>& entities = m_regions[index].entities;

			THROW_INTERNAL_ERROR_IF("World streaming: a child of an entity of its region has to be detached before it is released",
				std::ranges::contains(entities, entity) && std::ranges::contains(entities, parent));
		}

	// also the region which is being created, whose entities the game can see already
	if (m_creating != SIZE_MAX && !registry.Get<HierarchyComponent>(entity).parent.IsNull())
	{
		const std::vector<Entity>& entities = m_regions[m_creating].creation->GetResult().entities;

		THROW_INTERNAL_ERROR_IF("World streaming: a child of an entity of its region has to be detached before it is released",
			std::ranges::contains(entities, entity) && std::ranges::contains(entities, registry.Get<HierarchyComponent>(entity).parent));
	}

	std::unordered_set<Entity> released;
	std::vector<Entity> open = { entity };

	while (!open.empty())
	{
		const Entity next = open.back();
		open.pop_back();

		released.insert(next);

		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(next).children;
		open.insert(open.end(), children.begin(), children.end());
	}

	size_t count = 0;

	for (const size_t index : m_active)
		count += std::erase_if(m_regions[index].entities, [&released](Entity owned) { return released.contains(owned); });

	if (m_creating != SIZE_MAX)
	{
		SceneCreation& creation = *m_regions[m_creating].creation;

		count += static_cast<size_t>(std::ranges::count_if(creation.GetResult().entities,
			[&released](Entity owned) { return released.contains(owned); }));
		creation.Release(released);
	}

	return count != 0;
}

void WorldStreaming::SetLoadedCallback(LoadedCallback callback)
{
	m_onLoaded = std::move(callback);
}

void WorldStreaming::SetUnloadCallback(UnloadCallback callback)
{
	m_onUnload = std::move(callback);
}

WorldRegionCoordinates WorldStreaming::GetCoordinates(const DirectX::XMFLOAT3& position) const
{
	return { ToCoordinate((static_cast<double>(position.x) - m_origin.x) / m_regionSize),
		ToCoordinate((static_cast<double>(position.z) - m_origin.y) / m_regionSize) };
}

bool WorldStreaming::HasRegion(WorldRegionCoordinates region) const
{
	return FindRegion(region) != nullptr;
}

WorldRegionState WorldStreaming::GetState(WorldRegionCoordinates region) const
{
	const Region* found = FindRegion(region);

	return found != nullptr ? found->state : WorldRegionState::Unloaded;
}

std::vector<Entity> WorldStreaming::GetEntities(WorldRegionCoordinates region) const
{
	std::vector<Entity> entities;

	if (const Region* found = FindRegion(region))
		for (const Entity entity : found->entities)
			if (m_scene.IsAlive(entity))
				entities.push_back(entity);

	return entities;
}

const std::string& WorldStreaming::GetError(WorldRegionCoordinates region) const
{
	static const std::string none;

	const Region* found = FindRegion(region);

	return found != nullptr ? found->error : none;
}

WorldStreamingCounts WorldStreaming::GetCounts() const
{
	WorldStreamingCounts counts;
	counts.regions = m_regions.size();

	for (const size_t index : m_active)
	{
		const Region& region = m_regions[index];

		counts.loaded += region.state == WorldRegionState::Loaded;
		counts.preparing += region.state == WorldRegionState::Preparing;
		counts.failed += region.state == WorldRegionState::Failed;
		counts.entities += static_cast<size_t>(std::ranges::count_if(region.entities, [this](Entity entity) { return m_scene.IsAlive(entity); }));
	}

	return counts;
}

float WorldStreaming::GetProgress() const
{
	const std::vector<NearRegion> wanted = FindNear(m_options.loadRadius);

	if (wanted.empty())
		return 1.0f;

	float done = 0.0f;

	for (const NearRegion& candidate : wanted)
	{
		const Region& region = m_regions[candidate.index];

		if (region.state == WorldRegionState::Loaded || region.state == WorldRegionState::Failed)
			done += 1.0f;
		else if (region.state == WorldRegionState::Preparing)
		{
			// the last part is for creating it
			done += region.creation != nullptr ? 0.9f + region.creation->GetProgress() * 0.1f : region.preparation.GetProgress() * 0.9f;
		}
	}

	return done / static_cast<float>(wanted.size());
}

const WorldStreaming::Region* WorldStreaming::FindRegion(WorldRegionCoordinates region) const
{
	const auto found = m_byCoordinates.find(GetKey(region.x, region.z));

	return found != m_byCoordinates.end() ? &m_regions[found->second] : nullptr;
}

double WorldStreaming::GetDistance(const Region& region) const
{
	const double minX = m_origin.x + region.coordinates.x * m_regionSize;
	const double minZ = m_origin.y + region.coordinates.z * m_regionSize;

	double distance = std::numeric_limits<double>::infinity();

	for (const DirectX::XMFLOAT3& point : m_points)
	{
		const double x = (std::max)({ minX - point.x, 0.0, point.x - (minX + m_regionSize) });
		const double z = (std::max)({ minZ - point.z, 0.0, point.z - (minZ + m_regionSize) });

		distance = (std::min)(distance, std::hypot(x, z));
	}

	return distance;
}

std::vector<WorldStreaming::NearRegion> WorldStreaming::FindNear(double radius) const
{
	std::vector<NearRegion> found;

	const auto add = [&](size_t index)
		{
			if (const double distance = GetDistance(m_regions[index]); distance <= radius)
				found.push_back({ distance, index });
		};

	// the squares around each point, so that the cost doesn't grow with the map. All regions if that is less work
	std::vector<std::pair<WorldRegionCoordinates, WorldRegionCoordinates>> ranges;
	double squares = 0.0;

	for (const DirectX::XMFLOAT3& point : m_points)
	{
		const float reach = static_cast<float>(radius);
		WorldRegionCoordinates first = GetCoordinates({ point.x - reach, 0.0f, point.z - reach });
		const WorldRegionCoordinates last = GetCoordinates({ point.x + reach, 0.0f, point.z + reach });

		// a square which only touches the circle with its far edge is within the radius too
		first.x--;
		first.z--;

		squares += (static_cast<double>(last.x) - first.x + 1.0) * (static_cast<double>(last.z) - first.z + 1.0);
		ranges.emplace_back(first, last);
	}

	if (squares >= static_cast<double>(m_regions.size()))
	{
		for (size_t index = 0; index < m_regions.size(); index++)
			add(index);
	}
	else
		for (const auto& [first, last] : ranges)
			for (int x = first.x; x <= last.x; x++)
				for (int z = first.z; z <= last.z; z++)
					if (const auto region = m_byCoordinates.find(GetKey(x, z)); region != m_byCoordinates.end())
						add(region->second);

	std::ranges::sort(found, [](const NearRegion& left, const NearRegion& right)
		{
			return left.distance != right.distance ? left.distance < right.distance : left.index < right.index;
		});

	// points which are close to each other find the same ones
	const auto repeated = std::ranges::unique(found, {}, &NearRegion::index);
	found.erase(repeated.begin(), repeated.end());

	return found;
}

void WorldStreaming::SetState(size_t index, WorldRegionState state)
{
	Region& region = m_regions[index];

	// cancelled, which removes what was created of it
	const bool isCancelled = region.creation != nullptr && state != WorldRegionState::Preparing;

	if (isCancelled)
		region.creation.reset();

	if (region.state == WorldRegionState::Unloaded && state != WorldRegionState::Unloaded)
		m_active.push_back(index);
	else if (region.state != WorldRegionState::Unloaded && state == WorldRegionState::Unloaded)
		std::erase(m_active, index);

	region.state = state;

	if (state != WorldRegionState::Preparing)
		region.preparation = {};

	if (state != WorldRegionState::Failed)
		region.error.clear();

	if (isCancelled)
		EndCreation(region);
}

void WorldStreaming::StartPreparation(size_t index, JobPriority priority)
{
	Region& region = m_regions[index];

	region.preparation = AssetPreparation::PrepareScene(m_jobs, m_context, region.scene, priority);
	SetState(index, WorldRegionState::Preparing);
}

void WorldStreaming::DropUnwanted()
{
	for (const size_t index : std::vector<size_t>(m_active))
	{
		const Region& region = m_regions[index];

		if (region.state != WorldRegionState::Loaded && GetDistance(region) > m_options.unloadRadius)
			SetState(index, WorldRegionState::Unloaded);
	}
}

size_t WorldStreaming::FindRegionToUnload() const
{
	size_t found = SIZE_MAX;
	double farthest = m_options.unloadRadius;

	for (const size_t index : m_active)
	{
		if (m_regions[index].state != WorldRegionState::Loaded)
			continue;

		if (const double distance = GetDistance(m_regions[index]); distance > farthest)
		{
			farthest = distance;
			found = index;
		}
	}

	return found;
}

size_t WorldStreaming::FindRegionToCreate() const
{
	size_t found = SIZE_MAX;
	double nearest = std::numeric_limits<double>::infinity();

	for (const size_t index : m_active)
	{
		const Region& region = m_regions[index];

		if (region.state != WorldRegionState::Preparing || !region.preparation.IsDone())
			continue;

		if (const double distance = GetDistance(region); distance < nearest)
		{
			nearest = distance;
			found = index;
		}
	}

	return found;
}

void WorldStreaming::Create(size_t index, double milliseconds)
{
	Region& region = m_regions[index];

	const std::unordered_set<std::string> before = m_scene.GetMaterialNames();

	bool isDone = false;
	std::string error;

	try
	{
		if (region.creation == nullptr)
		{
			region.creation = SceneCreation::FromAsset(m_scene, region.scene, m_context);
			m_creating = index;
		}

		isDone = region.creation->Step(milliseconds);
	}
	catch (...)
	{
		error = SceneContent::GetExceptionReason();
	}

	// only of this step, so that those which the game adds meanwhile are not counted
	for (const std::string& name : m_scene.GetMaterialNames())
		if (!before.contains(name))
			region.materials.insert(name);

	if (!error.empty())
	{
		region.creation.reset();
		SetState(index, WorldRegionState::Failed);
		region.error = std::move(error);
		EndCreation(region);

		return;
	}

	if (!isDone)
		return;

	const SceneLoadResult result = region.creation->GetResult();

	region.creation.reset();
	SetState(index, WorldRegionState::Loaded);
	region.entities = result.entities;
	EndCreation(region);

	if (m_onLoaded)
		m_onLoaded(region.coordinates, result.entities, result.issues);
}

void WorldStreaming::EndCreation(Region& region)
{
	m_creating = SIZE_MAX;
	m_materials.merge(region.materials);
	region.materials.clear();

	ReleaseMaterials();
}

void WorldStreaming::ReleaseMaterials()
{
	// a half created region can need materials which no entity has yet
	if (m_creating == SIZE_MAX)
		m_scene.ReleaseUnusedMaterials(m_context.graphics, m_materials);
}

void WorldStreaming::Unload(size_t index)
{
	Region& region = m_regions[index];

	if (m_onUnload)
	{
		// a copy, since the callback may release some
		const std::vector<Entity> entities = GetEntities(region.coordinates);
		m_onUnload(region.coordinates, entities);
	}

	// everything below a root goes with it
	for (const Entity entity : region.entities)
		if (m_scene.IsAlive(entity) && m_scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull())
			m_scene.DestroyEntity(entity);

	region.entities = {};
	SetState(index, WorldRegionState::Unloaded);

	ReleaseMaterials();
}
