#include "EditorNeighbours.h"

#include "Assets/AssetFile.h"
#include "Error/ErrorHandler.h"
#include "Scene/EntityFactory.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/EndpointComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/NavigationAgentComponent.h"
#include "Scene/Components/NavigationAreaComponent.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PhysicsJointsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/RagdollComponent.h"
#include "Scene/Components/SceneActionsComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TerrainLockedComponent.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "Scene/Components/UnsavedComponent.h"

#include <chrono>

EditorNeighbours::Numbering::Numbering(Scene& scene, std::uint64_t& next)
	:
	m_scene(scene),
	m_next(next),
	m_numbering(scene.GetNumbering())
{
	SceneNumbering own = m_numbering;
	own.nextId = next;
	scene.SetNumbering(std::move(own));
}

EditorNeighbours::Numbering::~Numbering()
{
	m_next = m_scene.GetNumbering().nextId;
	m_scene.SetNumbering(std::move(m_numbering));
}

EditorNeighbours::EditorNeighbours(EditorDocument& document, JobSystem* jobs)
	:
	m_document(document),
	m_pJobs(jobs)
{}


void EditorNeighbours::SetRegions(std::vector<Region> regions)
{
	std::vector<Slot> slots;
	slots.reserve(regions.size());

	for (Region& region : regions)
	{
		const auto found = std::ranges::find_if(m_slots, [&](const Slot& slot)
			{
				return slot.region.place == region.place && slot.region.scene == region.scene;
			});

		if (found != m_slots.end())
		{
			slots.push_back(std::move(*found));
			m_slots.erase(found);
		}
		else
			slots.push_back({ std::move(region) });
	}

	for (Slot& slot : m_slots)
		Remove(slot);

	m_slots = std::move(slots);
}

void EditorNeighbours::SetSun(bool isWanted)
{
	m_isSunWanted = isWanted;
}

void EditorNeighbours::Update(double milliseconds)
{
	m_milliseconds = milliseconds;

	UpdateSun();

	// those of removed ones are gone by now
	if (!m_released.empty() && !IsBusy())
	{
		std::unordered_set<std::string> names(m_released.begin(), m_released.end());
		m_document.GetScene().ReleaseUnusedMaterials(m_document.GetContext().graphics, names);

		// those which are gone, so that a later one of the same name is one of the user
		const std::unordered_set<std::string> left = m_document.GetScene().GetMaterialNames();
		std::erase_if(m_released, [&left](const std::string& name) { return left.contains(name); });
		m_document.ForgetLeftOutMaterials(m_released);
		m_released.clear();
	}

	if (m_calls++ % 30 == 0)
		CheckFiles();

	// one after the other, so that they come without stalls
	for (Slot& slot : m_slots)
		switch (slot.state)
		{
			case Slot::State::Waiting:
				Start(slot);
				return;

			case Slot::State::Preparing:
				if (!slot.preparation.IsValid() || slot.preparation.IsDone())
					Create(slot);

				return;

			case Slot::State::Creating:
				Create(slot);
				return;

			default:
				break;
		}
}

void EditorNeighbours::CheckFiles()
{
	for (Slot& slot : m_slots)
	{
		if (slot.state == Slot::State::Waiting)
			continue;

		std::error_code error;
		const std::filesystem::file_time_type time = std::filesystem::last_write_time(slot.region.scene, error);

		// saved anew, or there again
		if (!error && time != slot.time)
		{
			Region region = slot.region;
			Remove(slot);
			slot = { std::move(region) };
		}
	}
}

void EditorNeighbours::Clear()
{
	for (Slot& slot : m_slots)
		Remove(slot);

	m_slots.clear();
	m_released.clear();

	if (m_document.GetScene().IsAlive(m_sun))
		m_document.GetScene().DestroyEntity(m_sun);

	m_sun = {};
	m_calls = 0;
}

bool EditorNeighbours::IsBusy() const
{
	return std::ranges::any_of(m_slots, [](const Slot& slot)
		{
			return slot.state != Slot::State::Shown && slot.state != Slot::State::Failed;
		});
}

bool EditorNeighbours::IsShown(WorldRegionCoordinates place) const
{
	const Slot* slot = Find(place);

	return slot != nullptr && slot->state == Slot::State::Shown;
}

std::vector<Entity> EditorNeighbours::GetEntities(WorldRegionCoordinates place) const
{
	std::vector<Entity> entities;

	if (const Slot* slot = Find(place))
		for (const Entity entity : slot->entities)
			if (m_document.GetScene().IsAlive(entity))
				entities.push_back(entity);

	return entities;
}

std::string EditorNeighbours::GetProblem(WorldRegionCoordinates place) const
{
	const Slot* slot = Find(place);

	return slot != nullptr ? slot->problem : std::string();
}

size_t EditorNeighbours::GetShownCount() const
{
	return static_cast<size_t>(std::ranges::count_if(m_slots, [](const Slot& slot) { return slot.state == Slot::State::Shown; }));
}

const EditorNeighbours::Slot* EditorNeighbours::Find(WorldRegionCoordinates place) const
{
	const auto found = std::ranges::find_if(m_slots, [&](const Slot& slot) { return slot.region.place == place; });

	return found != m_slots.end() ? &*found : nullptr;
}

SceneLoadContext EditorNeighbours::MakeContext() const
{
	SceneLoadContext context = m_document.GetContext();
	context.isAdditive = true;
	context.keepsUnknownComponents = false;
	context.audio = nullptr;
	context.findBus = nullptr;

	return context;
}

void EditorNeighbours::Start(Slot& slot)
{
	std::error_code error;
	slot.time = std::filesystem::last_write_time(slot.region.scene, error);

	try
	{
		slot.content = std::make_shared<SceneContentAsset>(AssetFile::Read(slot.region.scene, AssetType::Scene, SceneFile::version));

		if (m_pJobs != nullptr)
			slot.preparation = AssetPreparation::PrepareContent(*m_pJobs, MakeContext(), slot.content->content, JobPriority::Background);

		slot.state = Slot::State::Preparing;
	}
	catch (const ErrorHandler::Exception& exception)
	{
		Fail(slot, exception.what());
	}
	catch (const std::exception& exception)
	{
		Fail(slot, exception.what());
	}
}

void EditorNeighbours::Create(Slot& slot)
{
	Scene& scene = m_document.GetScene();
	const Numbering numbering(scene, m_nextId);
	const std::unordered_set<std::string> before = scene.GetMaterialNames();
	std::string problem;

	try
	{
		if (slot.creation == nullptr)
		{
			slot.creation = SceneCreation::FromContent(scene, slot.content, MakeContext());
			slot.state = Slot::State::Creating;
		}

		if (slot.creation->Step(m_milliseconds))
			slot.state = Slot::State::Shown;

		Take(slot);
	}
	catch (const ErrorHandler::Exception& exception)
	{
		problem = exception.what();
	}
	catch (const std::exception& exception)
	{
		problem = exception.what();
	}

	std::vector<std::string> added;

	for (const std::string& name : scene.GetMaterialNames())
		if (!before.contains(name))
			added.push_back(name);

	if (!added.empty())
	{
		m_document.LeaveOutMaterials(added);
		slot.materials.insert(slot.materials.end(), added.begin(), added.end());
	}

	if (!problem.empty())
		Fail(slot, std::move(problem));
	else if (slot.state == Slot::State::Shown)
	{
		slot.creation.reset();
		slot.preparation = {};
		slot.content.reset();
		slot.seen.clear();
	}
}

void EditorNeighbours::Take(Slot& slot)
{
	Scene& scene = m_document.GetScene();
	Registry& registry = scene.GetRegistry();

	for (const Entity entity : slot.creation->GetResult().entities)
	{
		if (!scene.IsAlive(entity) || !slot.seen.insert(entity).second)
			continue;

		slot.entities.push_back(entity);
		registry.Add<UnsavedComponent>(entity);

		if (registry.Has<TerrainComponent>(entity))
			registry.Add<TerrainLockedComponent>(entity);

		const bool isLight = registry.Has<PointLightComponent>(entity) || registry.Has<SpotLightComponent>(entity);
		const bool isDevice = isLight || registry.Has<CameraComponent>(entity);

		// before their bodies
		registry.Remove<PhysicsJointsComponent>(entity);
		registry.Remove<SceneActionsComponent>(entity);
		registry.Remove<PhysicsComponent>(entity);
		registry.Remove<RagdollComponent>(entity);
		registry.Remove<AudioSourceComponent>(entity);
		registry.Remove<AudioGeometryComponent>(entity);
		registry.Remove<AudioReverbVolumeComponent>(entity);
		registry.Remove<ParticleEffectComponent>(entity);
		registry.Remove<NavigationAgentComponent>(entity);
		registry.Remove<NavigationAreaComponent>(entity);
		registry.Remove<EndpointComponent>(entity);
		registry.Remove<UiDocumentComponent>(entity);

		// lights and cameras go with the small meshes which mark them, unless something hangs below
		if (isDevice && registry.Get<HierarchyComponent>(entity).children.empty())
			scene.DestroyEntity(entity);
		else
		{
			registry.Remove<PointLightComponent>(entity);
			registry.Remove<SpotLightComponent>(entity);
			registry.Remove<DirectionalLightComponent>(entity);
			registry.Remove<CameraComponent>(entity);
		}
	}
}

void EditorNeighbours::Remove(Slot& slot)
{
	Scene& scene = m_document.GetScene();

	// also what is half made
	{
		const Numbering numbering(scene, m_nextId);
		slot.creation.reset();
	}

	for (const Entity entity : slot.entities)
		if (scene.IsAlive(entity) && scene.GetRegistry().Get<HierarchyComponent>(entity).parent.IsNull())
			scene.DestroyEntity(entity);

	m_released.insert(m_released.end(), slot.materials.begin(), slot.materials.end());

	slot.preparation = {};
	slot.content.reset();
	slot.entities.clear();
	slot.seen.clear();
	slot.materials.clear();
}

void EditorNeighbours::Fail(Slot& slot, std::string problem)
{
	Remove(slot);
	slot.state = Slot::State::Failed;
	slot.problem = std::move(problem);
}

void EditorNeighbours::UpdateSun()
{
	Scene& scene = m_document.GetScene();
	Registry& registry = scene.GetRegistry();
	bool hasOwn = false;

	registry.ForEach<DirectionalLightComponent>([&](Entity entity, const DirectionalLightComponent&)
		{
			hasOwn = hasOwn || m_document.IsListed(entity);
		});

	const bool isNeeded = m_isSunWanted && !hasOwn;

	if (isNeeded && !scene.IsAlive(m_sun))
	{
		const Numbering numbering(scene, m_nextId);

		m_sun = EntityFactory::CreateDirectionalLight(scene, { 0.9f, 0.5f, 0.0f }, { 2.6f, 2.45f, 2.2f });
		registry.Add<UnsavedComponent>(m_sun);
		scene.SetName(m_sun, "Editor sun", 0);
	}
	else if (!isNeeded && scene.IsAlive(m_sun))
	{
		scene.DestroyEntity(m_sun);
		m_sun = {};
	}
}
