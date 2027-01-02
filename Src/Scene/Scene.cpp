#include "Scene.h"
#include "MeshReplacement.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Bindables/TransformBuffer.h"
#include "Graphics/Bindables/InstancePropertiesBuffer.h"
#include "Graphics/Bindables/LightBuffer.h"
#include "Graphics/Bindables/SkinBuffers.h"
#include "Physics/PhysicsWorld.h"
#include "Audio/AudioSystem.h"

#include "EntityFactory.h"
#include "ModelImporter.h"
#include "RenderTechnique.h"
#include "RenderTextureView.h"
#include "SceneActions.h"

#include "Components/TerrainComponent.h"
#include "Components/AudioGeometryComponent.h"
#include "Components/AudioReverbVolumeComponent.h"
#include "Components/AudioSourceComponent.h"
#include "Components/CameraComponent.h"
#include "Components/CameraRenderTargetComponent.h"
#include "Components/DestroyedComponent.h"
#include "Ragdolls.h"
#include "Components/HierarchyComponent.h"
#include "Components/IdComponent.h"
#include "Components/LodComponent.h"
#include "Components/MaterialComponent.h"
#include "Components/MeshComponent.h"
#include "Components/NameComponent.h"
#include "Components/ParticleEffectComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkinComponent.h"
#include "Components/TransformComponent.h"
#include "Components/ViewModelComponent.h"

#include "Systems/AnimationSystem.h"
#include "Systems/AudioSceneSystem.h"
#include "Systems/CameraSystem.h"
#include "Systems/EntityOrder.h"
#include "Systems/LightSystem.h"
#include "Systems/MeshSystem.h"
#include "Systems/PhysicsSystem.h"
#include "Systems/RenderViewSelection.h"
#include "Systems/TransformSystem.h"

#include "Macros/ErrorMacros.h"

#include "Graphics/Core/Pix.h"

#include <algorithm>

Registry& Scene::GetRegistry()
{
	return m_registry;
}

const Registry& Scene::GetRegistry() const
{
	return m_registry;
}

Entity Scene::CreateEntity(std::string name)
{
	const unsigned int nameIndex = m_nameCounters[name];

	return AddEntity(std::move(name), m_nextId, nameIndex);
}

void Scene::ResetNameCounters()
{
	THROW_OBJECT_STATE_ERROR_IF("The names of a scene with entities can't be counted anew", m_registry.GetEntityCount() != 0);

	m_nameCounters.clear();
}

SceneNumbering Scene::GetNumbering() const
{
	return { m_nextId, m_nameCounters };
}

void Scene::SetNumbering(SceneNumbering numbering)
{
	m_nextId = numbering.nextId;
	m_nameCounters = std::move(numbering.names);
}

Entity Scene::AddEntity(std::string name, std::uint64_t id, unsigned int nameIndex)
{
	const Entity entity = m_registry.Create();
	SetUpEntity(entity, std::move(name), id, nameIndex);

	return entity;
}

void Scene::SetUpEntity(Entity entity, std::string name, std::uint64_t id, unsigned int nameIndex)
{
	m_registry.Add<IdComponent>(entity).id = id;
	m_nextId = (std::max)(m_nextId, id + 1);

	unsigned int& nameCounter = m_nameCounters[name];
	nameCounter = (std::max)(nameCounter, nameIndex + 1);

	NameComponent& nameComponent = m_registry.Add<NameComponent>(entity);
	nameComponent.index = nameIndex;
	nameComponent.name = std::move(name);

	m_registry.Add<TransformComponent>(entity);
	m_registry.Add<HierarchyComponent>(entity);

	// the roots are sorted by id. Only an entity of a load in steps can be older than the last one
	if (!m_rootEntities.empty() && m_registry.IsValid(m_rootEntities.back()) && m_registry.Get<IdComponent>(m_rootEntities.back()).id > id)
		m_rootOrderOutdated = true;

	m_rootEntities.push_back(entity);
	m_hierarchyRevision++;
}

void Scene::DestroyEntity(Entity entity)
{
	if (!IsAlive(entity))
		return;

	m_registry.Add<DestroyedComponent>(entity);

	m_timerScheduler.CancelAll(entity);
	m_coroutineScheduler.StopAll(entity);

	// a load in steps reserves handles, which have nothing yet
	if (const HierarchyComponent* hierarchy = m_registry.TryGet<HierarchyComponent>(entity))
		for (const Entity child : hierarchy->children)
			DestroyEntity(child);
}

bool Scene::IsAlive(Entity entity) const
{
	return m_registry.IsValid(entity) && !m_registry.Has<DestroyedComponent>(entity);
}

void Scene::SetParent(Entity child, Entity parent)
{
	THROW_INTERNAL_ERROR_IF("Tried to change parent of a destroyed entity", !IsAlive(child));
	THROW_INTERNAL_ERROR_IF("Parent was destroyed", !parent.IsNull() && !IsAlive(parent));
	THROW_OBJECT_STATE_ERROR_IF("Entity with a physics body can't become a child", !parent.IsNull() && m_registry.Has<PhysicsComponent>(child));

	for (Entity ancestor = parent; !ancestor.IsNull(); ancestor = m_registry.Get<HierarchyComponent>(ancestor).parent)
	{
		THROW_INTERNAL_ERROR_IF("Entity can't become a child of itself or of its descendants", ancestor == child);
	}

	HierarchyComponent& hierarchy = m_registry.Get<HierarchyComponent>(child);

	const Entity previousParent = hierarchy.parent;

	if (!previousParent.IsNull())
		std::erase(m_registry.Get<HierarchyComponent>(previousParent).children, child);

	hierarchy.parent = parent;

	if (!parent.IsNull())
		m_registry.Get<HierarchyComponent>(parent).children.push_back(child);

	// the world matrix depends on the parent
	m_registry.Get<TransformComponent>(child).MarkChanged();

	// setting the same parent again still moves the child to the end of its siblings
	if (!previousParent.IsNull() || !parent.IsNull())
		m_hierarchyRevision++;

	if (previousParent.IsNull() != parent.IsNull())
		m_rootOrderOutdated = true;
}

const std::vector<Entity>& Scene::GetRootEntities()
{
	if (!m_rootOrderOutdated)
		return m_rootEntities;

	std::vector<std::pair<std::uint64_t, Entity>> roots; // id and entity

	m_registry.ForEach<HierarchyComponent>([&](Entity entity, const HierarchyComponent& hierarchy)
		{
			if (hierarchy.parent.IsNull())
				roots.emplace_back(m_registry.Get<IdComponent>(entity).id, entity);
		});

	std::ranges::sort(roots, {}, [](const auto& root) { return root.first; });

	m_rootEntities.clear();

	for (const auto& [id, entity] : roots)
		m_rootEntities.push_back(entity);

	m_rootOrderOutdated = false;

	return m_rootEntities;
}

std::uint64_t Scene::GetHierarchyRevision() const
{
	return m_hierarchyRevision;
}

std::string Scene::GetDisplayName(Entity entity) const
{
	const NameComponent& nameComponent = m_registry.Get<NameComponent>(entity);

	std::string displayName = nameComponent.name;

	if (nameComponent.index > 0)
	{
		displayName += " (";
		displayName += std::to_string(nameComponent.index);
		displayName += ")";
	}

	return displayName;
}

void Scene::SetName(Entity entity, std::string name, std::optional<unsigned int> nameIndex)
{
	THROW_INTERNAL_ERROR_IF("Tried to rename a destroyed entity", !IsAlive(entity));

	unsigned int& counter = m_nameCounters[name];
	const unsigned int index = nameIndex.value_or(counter);
	counter = (std::max)(counter, index + 1);

	NameComponent& component = m_registry.Get<NameComponent>(entity);
	component.name = std::move(name);
	component.index = index;
}

Entity Scene::FindEntity(const std::string& name) const
{
	for (const Entity entity : GetEntitiesByAge<NameComponent>(m_registry))
		if (IsAlive(entity) && GetDisplayName(entity) == name)
			return entity;

	return {};
}

void Scene::AddSystem(UpdateStage stage, std::string name, std::function<void(Scene&, float)> function)
{
	m_systemScheduler.AddSystem(stage, std::move(name), std::move(function));
}

void Scene::RunSystems(UpdateStage stage, float deltaTime)
{
	m_systemScheduler.Run(stage, *this, deltaTime);
}

const SystemScheduler& Scene::GetSystemScheduler() const
{
	return m_systemScheduler;
}

Entity Scene::GetActiveCamera() const
{
	return m_activeCamera;
}

CameraComponent& Scene::GetActiveCameraComponent()
{
	return m_registry.Get<CameraComponent>(m_activeCamera);
}

void Scene::SetActiveCamera(Entity camera)
{
	THROW_INTERNAL_ERROR_IF("Tried to activate an entity which isn't a living camera", !IsAlive(camera) || !m_registry.Has<CameraComponent>(camera));

	if (camera == m_activeCamera)
		return;

	m_activeCamera = camera;
	m_activeCameraSwitched = true;
}

TerrainComponent& Scene::AddTerrain(Entity entity, std::shared_ptr<const TerrainTileData> tile)
{
	THROW_INTERNAL_ERROR_IF("Tried to add terrain without a tile", tile == nullptr);

	tile->Validate();

	// a changed tile belongs to the entity which changed it, and changes with it
	if (tile->changes.GetRevision() != 0)
	{
		std::shared_ptr<TerrainTileData> copy = std::make_shared<TerrainTileData>(*tile);
		copy->changes = {};
		tile = std::move(copy);
	}

	TerrainComponent& terrain = m_registry.Add<TerrainComponent>(entity);
	terrain.tile = std::move(tile);

	return terrain;
}

TerrainSettings& Scene::GetTerrainSettings()
{
	return m_terrainSettings;
}

void Scene::UpdateFreeCamera(const Input& input, bool isCursorLocked, float deltaTime)
{
	CameraSystem::UpdateInput(m_registry, m_activeCamera, input, isCursorLocked, deltaTime);
}

const std::vector<ShadowView>& Scene::GetShadowViews() const
{
	return m_shadowViews;
}

unsigned int Scene::GetPointLightCount() const
{
	unsigned int count = 0;

	m_registry.ForEach<PointLightComponent>([&](Entity entity, const PointLightComponent&)
		{
			if (IsAlive(entity))
				count++;
		});

	return count;
}

const std::vector<RenderTextureView>& Scene::GetRenderTextureViews() const
{
	return m_renderTextureViews;
}

void Scene::ResetTemporalHistory()
{
	m_resetTemporalHistory = true;
}

bool Scene::HasMotionHistory() const
{
	return m_transformHistory.IsActive();
}

const std::vector<std::uint8_t>& Scene::GetMovedIndices() const
{
	return m_transformHistory.GetMoved();
}

void Scene::UploadViewLighting(Graphics& graphics, size_t view)
{
	const LightingData& lighting = m_renderTextureViews.at(view).lighting;
	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();
	const unsigned int index = static_cast<unsigned int>(view);

	m_sceneLightingBuffer->Override(graphics, commandList, &lighting.scene, 1, index);
	m_pointLightBuffer->Override(graphics, commandList, lighting.pointLights.data(), lighting.pointLights.size(), index);
	m_spotLightBuffer->Override(graphics, commandList, lighting.spotLights.data(), lighting.spotLights.size(), index);
}

void Scene::RestoreLighting(Graphics& graphics)
{
	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	m_sceneLightingBuffer->Restore(graphics, commandList);
	m_pointLightBuffer->Restore(graphics, commandList);
	m_spotLightBuffer->Restore(graphics, commandList);
}

SceneEnvironment& Scene::GetEnvironment()
{
	return m_environment;
}

PostProcessSettings& Scene::GetPostProcess()
{
	return m_postProcess;
}

void Scene::SetJobSystem(JobSystem* jobs)
{
	m_pJobs = jobs;
}

JobSystem* Scene::GetJobSystem() const
{
	return m_pJobs;
}

void Scene::AddMaterial(std::string name, std::shared_ptr<Material> material, bool isFromModel)
{
	const auto [found, isNew] = m_materials.try_emplace(std::move(name), std::move(material));

	if (isNew && !isFromModel && found->second != nullptr)
		m_materialData.try_emplace(found->first, MaterialData{ found->second->GetFilePath(), found->second->GetProperties(), found->second->IsSkinned() });
}

void Scene::AddMaterialData(std::string name, MaterialData data)
{
	// a material which is there already is kept, also one of a model which isn't saved
	if (!m_materials.contains(name))
		m_materialData.try_emplace(std::move(name), std::move(data));
}

const std::map<std::string, MaterialData>& Scene::GetMaterialData() const
{
	return m_materialData;
}

std::shared_ptr<Material> Scene::GetMaterial(const std::string& name)
{
	auto found = m_materials.find(name);

	THROW_INTERNAL_ERROR_IF("Failed to find material by name", found == m_materials.end());

	return found->second;
}

bool Scene::HasMaterial(const std::string& name) const
{
	return m_materials.contains(name);
}

std::unordered_set<std::string> Scene::GetMaterialNames() const
{
	std::unordered_set<std::string> names;

	for (const auto& [name, material] : m_materials)
		names.insert(name);

	for (const auto& [name, data] : m_materialData)
		names.insert(name);

	return names;
}

void Scene::ReleaseUnusedMaterials(Graphics* graphics, std::unordered_set<std::string>& names)
{
	if (names.empty())
		return;

	std::unordered_set<std::string> used;

	m_registry.ForEach<MaterialComponent>([&](Entity entity, const MaterialComponent& component)
		{
			if (IsAlive(entity))
				used.insert(component.materials.begin(), component.materials.end());
		});

	std::erase_if(names, [&](const std::string& name)
		{
			if (used.contains(name))
				return false;

			m_materialData.erase(name);

			if (const auto found = m_materials.find(name); found != m_materials.end())
			{
				// meshes of destroyed entities and the GPU may still use it
				if (graphics != nullptr && found->second != nullptr)
					graphics->GetFrameResourceDeleter()->DeleteResource(*graphics, std::move(found->second));

				m_materials.erase(found);

				// the count doesn't tell anymore which ones are new
				m_initializedMaterialCount = 0;
			}

			return true;
		});
}

void Scene::SetNewMeshBudget(double milliseconds)
{
	m_newMeshMilliseconds = milliseconds;
}

void Scene::InitializeAllNewMeshesAtOnce()
{
	m_registry.ForEach<MeshComponent>([](Entity, MeshComponent& mesh)
		{
			mesh.canWait = false;
		});
}

Entity Scene::AddModelFromFile(Graphics& graphics, const char* path, float scale)
{
	return ModelImporter::AddModelFromFile(&graphics, path, scale, *this);
}

Entity Scene::AddModelFromFile(const char* path, float scale)
{
	return ModelImporter::AddModelFromFile(nullptr, path, scale, *this);
}

std::vector<Entity> Scene::AddModelsFromFile(Graphics& graphics, const char* path, float scale, unsigned int count)
{
	return ModelImporter::AddModelsFromFile(&graphics, path, scale, count, *this);
}

std::vector<Entity> Scene::AddModelsFromFile(const char* path, float scale, unsigned int count)
{
	return ModelImporter::AddModelsFromFile(nullptr, path, scale, count, *this);
}

void Scene::BeginInitialization(Graphics& graphics)
{
	// for now we will use graphic command list for simplicity
	graphics.GetRenderer().GetPipeline().GetGraphicCommandList()->Open(graphics);

	START_CPU_EVENT(PIX_COLOR(255, 0, 0), "Initialization");
}

void Scene::FinishInitialization(Graphics& graphics)
{
	Renderer& renderer = graphics.GetRenderer();
	Pipeline& pipeline = renderer.GetPipeline();

	END_CPU_EVENT();

	START_CPU_EVENT(PIX_COLOR(255, 255, 0), "Finishing Initialization");

	// entities destroyed by the application during its initialization
	RemoveDestroyedEntities(&graphics);

	SetValidActiveCamera(&graphics);

	InitializeLightBuffers(graphics, pipeline);

	InitializeCameraBuffer(graphics, pipeline);

	InitializeTransformBuffer(graphics, pipeline);

	InitializeSkinBuffers(graphics, pipeline);

	graphics.FinishInitialization();

	graphics.GetDescriptorHeap().Update(graphics);

	InitializeNewMaterials(graphics);

	MeshSystem::InitializeNewMeshes(graphics, *this, m_sceneIndices, m_changedEntities, m_lods);

	graphics.GetDescriptorHeap().Update(graphics);

	renderer.SubmitPassesJobs();

	renderer.AssignNewJobsToPasses();

	// passes read the active camera while initializing
	TransformSystem::Update(m_registry, m_changedEntities);

	UpdateCamerasAndLights(graphics);

	renderer.InitializePasses(graphics, *this);

	renderer.InitializeJobs(graphics);

	renderer.FinishInitialization(graphics);

	// the first update treats cameras and lights as changed
	m_forceChanged = true;

	END_CPU_EVENT();

	graphics.WaitForGPU();
}

void Scene::OnResize(unsigned int width, unsigned int height)
{
	if (width == 0 || height == 0)
		return;

	const float aspectRatio = static_cast<float>(width) / static_cast<float>(height);

	m_registry.ForEach<CameraComponent>([aspectRatio](Entity, CameraComponent& camera)
		{
			if (camera.settings.matchViewportAspect)
				camera.settings.aspectRatio = aspectRatio;
		});
}

ParticleEffectComponent& Scene::AddParticleEffect(Entity entity, ParticleEffectDescription description)
{
	THROW_INTERNAL_ERROR_IF("Tried to add a particle effect to a destroyed entity", !IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity already has a particle effect", m_registry.Has<ParticleEffectComponent>(entity));

	ParticleEffectComponent component;
	component.description = std::move(description);

	return m_registry.Add<ParticleEffectComponent>(entity, std::move(component));
}

Entity Scene::SpawnParticleEffect(ParticleEffectDescription description, DirectX::XMFLOAT3 position)
{
	const Entity entity = CreateEntity("Particle effect");

	m_registry.Get<TransformComponent>(entity).SetPosition(position);
	AddParticleEffect(entity, std::move(description)).destroyWhenFinished = true;

	return entity;
}

ParticleSystem& Scene::GetParticleSystem()
{
	return m_particles;
}

PhysicsComponent& Scene::AddPhysicsBody(Entity entity, PhysicsWorld& world, PhysicsBodyDescription description)
{
	THROW_INTERNAL_ERROR_IF("Tried to add a physics body to a destroyed entity", !IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Child entities can't have a physics body", !m_registry.Get<HierarchyComponent>(entity).parent.IsNull());
	THROW_OBJECT_STATE_ERROR_IF("Entity already has a physics body", m_registry.Has<PhysicsComponent>(entity));

	const TransformComponent& transform = m_registry.Get<TransformComponent>(entity);

	description.position = transform.GetPosition();
	DirectX::XMStoreFloat4(&description.rotation, transform.GetQuaternionRotation());
	description.userData = entity.ToUserData();

	PhysicsComponent component;
	component.description = description;
	component.body = world.CreateBody(description);
	component.previousPose = component.body->GetPose();
	component.appliedPose = component.previousPose;

	return m_registry.Add<PhysicsComponent>(entity, std::move(component));
}

void Scene::StorePhysicsPoses()
{
	// the start of each fixed step
	m_debugDraw.BeginFixedStep();

	PhysicsSystem::StorePreviousPoses(m_registry);
	Ragdolls::StorePreviousPoses(m_registry);
}

void Scene::ApplyPhysicsPoses(float alpha)
{
	m_debugDraw.EndFixedSteps();

	PhysicsSystem::ApplyPoses(m_registry, alpha);
	Ragdolls::ApplyPoses(m_registry, alpha);
}

void Scene::MoveBodiesToEntities()
{
	PhysicsSystem::FollowTransforms(m_registry);
}

void Scene::UpdateAnimations(float deltaTime)
{
	Ragdolls::Advance(m_registry, deltaTime);
	AnimationSystem::Update(m_registry, deltaTime, &m_animationEvents);
	Ragdolls::Record(m_registry, deltaTime);

	// a copy, so that the handler may replace itself
	if (const auto handler = m_animationEventHandler; handler != nullptr)
		for (std::size_t i = 0; i < m_animationEvents.size(); i++)
			if (IsAlive(m_animationEvents[i].entity))
				handler(m_animationEvents[i]);
}

const std::vector<SceneAnimationEvent>& Scene::GetAnimationEvents() const
{
	return m_animationEvents;
}

void Scene::SetAnimationEventHandler(std::function<void(const SceneAnimationEvent&)> handler)
{
	m_animationEventHandler = std::move(handler);
}

AudioSourceComponent& Scene::AddAudioSource(Entity entity, AudioSystem& audio, std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description)
{
	THROW_INTERNAL_ERROR_IF("Tried to add an audio source to a destroyed entity", !IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity already has an audio source", m_registry.Has<AudioSourceComponent>(entity));

	const AudioPose pose = AudioSceneSystem::GetPose(TransformSystem::CalculateWorldMatrix(m_registry, entity));

	AudioSourceComponent component;
	component.description = description;
	component.clip = std::move(clip);
	component.source = audio.CreateSource(component.clip, description, pose);

	return m_registry.Add<AudioSourceComponent>(entity, std::move(component));
}

AudioGeometryComponent& Scene::AddAudioGeometry(Entity entity, AudioSystem& audio, AudioMeshDescription description)
{
	auto mesh = std::make_shared<AudioGeometryMesh>();
	mesh->vertices = std::move(description.vertices);
	mesh->indices = std::move(description.indices);

	return AddAudioGeometry(entity, audio, std::move(mesh), description.material, description.isMovable);
}

AudioGeometryComponent& Scene::AddAudioGeometry(Entity entity, AudioSystem& audio, std::shared_ptr<const AudioGeometryMesh> mesh, const AudioMaterial& material, bool isMovable)
{
	THROW_INTERNAL_ERROR_IF("Tried to add audio geometry to a destroyed entity", !IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity already has audio geometry", m_registry.Has<AudioGeometryComponent>(entity));
	THROW_INTERNAL_ERROR_IF("Tried to add audio geometry without a mesh", mesh == nullptr);

	// a copy, since placing it changes the vertices
	AudioMeshDescription description;
	description.vertices = mesh->vertices;
	description.indices = mesh->indices;
	description.material = material;
	description.isMovable = isMovable;

	AudioSceneSystem::PlaceMesh(description, TransformSystem::CalculateWorldMatrix(m_registry, entity));

	AudioGeometryComponent component;
	component.material = description.material;
	component.isMovable = description.isMovable;
	component.geometry = audio.CreateGeometry(description);
	component.mesh = std::move(mesh);
	component.appliedPose = description.pose;

	return m_registry.Add<AudioGeometryComponent>(entity, std::move(component));
}

AudioReverbVolumeComponent& Scene::AddAudioReverbVolume(Entity entity, AudioSystem& audio, AudioReverbVolumeDescription description)
{
	THROW_INTERNAL_ERROR_IF("Tried to add an audio reverb volume to a destroyed entity", !IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity already has an audio reverb volume", m_registry.Has<AudioReverbVolumeComponent>(entity));

	description.pose = AudioSceneSystem::GetPose(TransformSystem::CalculateWorldMatrix(m_registry, entity));

	AudioReverbVolumeComponent component;
	component.description = description;
	component.volume = audio.CreateReverbVolume(description);
	component.appliedPose = component.volume->GetPose();

	return m_registry.Add<AudioReverbVolumeComponent>(entity, std::move(component));
}

void Scene::UpdateAudio(AudioSystem& audio, float deltaTime)
{
	// without a camera the listener stays where it was
	if (IsAlive(m_activeCamera))
	{
		const AudioPose pose = AudioSceneSystem::GetPose(m_registry.Get<TransformComponent>(m_activeCamera));

		if (m_isListenerTeleported || m_activeCamera != m_listenerCamera)
			audio.TeleportListener(pose);
		else
			audio.SetListener(pose);

		m_listenerCamera = m_activeCamera;
		m_isListenerTeleported = false;
	}

	AudioSceneSystem::ApplyPoses(m_registry);

	audio.Update(deltaTime);
}

void Scene::TeleportListener()
{
	m_isListenerTeleported = true;
}

void Scene::SetTimeScale(float timeScale)
{
	THROW_INTERNAL_ERROR_IF("Time scale must be finite and non-negative", timeScale < 0.0f || !std::isfinite(timeScale));

	m_timeScale = timeScale;
}

float Scene::GetTimeScale() const noexcept
{
	return m_timeScale;
}

TimerHandle Scene::SetTimeout(float delay, std::move_only_function<void()> callback, bool isRealtime)
{
	return m_timerScheduler.SetTimeout(delay, std::move(callback), isRealtime);
}

TimerHandle Scene::SetTimeout(Entity owner, float delay, std::move_only_function<void()> callback, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Tried to set a timeout on a destroyed entity", !IsAlive(owner));

	return m_timerScheduler.SetTimeout(owner, delay, std::move(callback), isRealtime);
}

TimerHandle Scene::SetInterval(float interval, std::move_only_function<void()> callback, bool isRealtime)
{
	return m_timerScheduler.SetInterval(interval, std::move(callback), isRealtime);
}

TimerHandle Scene::SetInterval(Entity owner, float interval, std::move_only_function<void()> callback, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Tried to set an interval on a destroyed entity", !IsAlive(owner));

	return m_timerScheduler.SetInterval(owner, interval, std::move(callback), isRealtime);
}

bool Scene::CancelTimer(TimerHandle handle)
{
	return m_timerScheduler.Cancel(handle);
}

void Scene::CancelTimers(Entity owner)
{
	m_timerScheduler.CancelAll(owner);
}

void Scene::CancelAllTimers()
{
	m_timerScheduler.CancelAll();
}

bool Scene::IsTimerActive(TimerHandle handle) const
{
	return m_timerScheduler.IsActive(handle);
}

TimerHandle Scene::DestroyAfter(Entity entity, float delay, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Tried to schedule destruction of a destroyed entity", !IsAlive(entity));

	// an action by name, so that scene files keep it
	return SceneActions::StartTimeout(*this, entity, delay, SceneActions::destroyEntity, isRealtime);
}

CoroutineHandle Scene::StartCoroutine(Coroutine coroutine)
{
	return m_coroutineScheduler.Start(std::move(coroutine));
}

CoroutineHandle Scene::StartCoroutine(Entity owner, Coroutine coroutine)
{
	THROW_INTERNAL_ERROR_IF("Tried to start a coroutine on a destroyed entity", !IsAlive(owner));

	return m_coroutineScheduler.Start(owner, std::move(coroutine));
}

bool Scene::StopCoroutine(CoroutineHandle handle)
{
	return m_coroutineScheduler.Stop(handle);
}

void Scene::StopCoroutines(Entity owner)
{
	m_coroutineScheduler.StopAll(owner);
}

void Scene::StopAllCoroutines()
{
	m_coroutineScheduler.StopAll();
}

bool Scene::IsCoroutineRunning(CoroutineHandle handle) const
{
	return m_coroutineScheduler.IsRunning(handle);
}

TimerScheduler& Scene::GetTimerScheduler()
{
	return m_timerScheduler;
}

const TimerScheduler& Scene::GetTimerScheduler() const
{
	return m_timerScheduler;
}

CoroutineScheduler& Scene::GetCoroutineScheduler()
{
	return m_coroutineScheduler;
}

const CoroutineScheduler& Scene::GetCoroutineScheduler() const
{
	return m_coroutineScheduler;
}

void Scene::UpdateFixedCoroutines(float fixedDeltaTime)
{
	m_coroutineScheduler.UpdateFixed(fixedDeltaTime);
}

void Scene::UpdateTimersAndCoroutines(float deltaTime)
{
	m_timerScheduler.Update(deltaTime * m_timeScale, deltaTime);
	m_coroutineScheduler.UpdateNormal(deltaTime * m_timeScale, deltaTime);
}

void Scene::UpdateEndOfFrameCoroutines()
{
	m_coroutineScheduler.UpdateEndOfFrame();
}

void Scene::DrawObjectInspector(Graphics& graphics)
{
	m_inspector.Draw(graphics, *this);
}

void Scene::Update(Graphics& graphics, float deltaTime)
{
	START_CPU_EVENT(PIX_COLOR(0, 0, 255), "Update");

	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Remove destroyed");

		RemoveDestroyedEntities(&graphics);

		for (const unsigned int sceneIndex : MeshReplacement::Apply(graphics, m_registry, m_sceneIndices.GetCount(), m_changedCasters, m_lods))
		{
			m_skins.Release(sceneIndex);
			m_transformHistory.Release(sceneIndex);
			m_mirrored.Release(sceneIndex);
			m_instanceProperties.Release(sceneIndex);
			m_sceneIndices.Release(sceneIndex);
		}
	}

	m_debugDraw.EndFrame();

	// before the cameras forget that they were switched
	TemporalState& temporalState = graphics.GetTemporalState();
	temporalState.resetHistory = graphics.IsUpscaled()
		&& (m_resetTemporalHistory || temporalState.resetRequested || m_activeCameraSwitched || !m_transformHistory.IsActive());
	temporalState.resetRequested = false;
	m_resetTemporalHistory = false;

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Transforms");

		TransformSystem::Update(m_registry, m_changedEntities);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Cameras and lights");

		UpdateCamerasAndLights(graphics);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Materials");

		for (const auto& [key, material] : m_materials)
			material->Update();
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Buffers and descriptors");

		UpdateGraphicResources(graphics);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Upload cameras and lights");

		UploadCameraAndLightBuffers(graphics);

		UpdateRenderTextureViews();

		m_shaderTime += deltaTime;

		for (const auto& [key, material] : m_materials)
			material->UpdateSurface(graphics, m_shaderTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Particles");

		UpdateParticles(graphics, deltaTime);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Update passes");

		graphics.GetRenderer().UpdatePasses(graphics, *this);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "New meshes");

		InitializeNewMeshes(graphics);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Upload skins");

		UpdateSkinBuffers(graphics);

		UpdateInstanceProperties(graphics);

		// surface shaders may cover other pixels, though neither transform nor pose changed
		m_registry.ForEach<SurfaceShapeComponent, MeshComponent>([&](Entity, SurfaceShapeComponent& shape, MeshComponent& mesh)
			{
				if (!mesh.initialized || (!MeshSystem::HasSurfaceShapeChanged(shape) && !m_instanceProperties.HasChanged(mesh.sceneIndex)))
					return;

				m_transformHistory.MarkMoved(mesh.sceneIndex);

				if (MeshSystem::CastsShadow(mesh))
					m_changedCasters.push_back(mesh.sceneIndex);
			});
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Upload transforms");

		UpdateTransformBuffer(graphics);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Levels of detail");

		UpdateLevelsOfDetail();
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Visibility");

		UpdateVisibility();
	}

	END_CPU_EVENT();
}

void Scene::RemoveAllEntities(Graphics* graphics)
{
	THROW_OBJECT_STATE_ERROR_IF("Scene has meshes, which need Graphics to be removed", graphics == nullptr && m_registry.Count<MeshComponent>() != 0);

	// copies, since destroying changes nothing in the list but removing does
	for (const Entity entity : std::vector<Entity>(m_rootEntities))
		DestroyEntity(entity);

	// without an active camera none is looked for
	m_activeCamera = {};

	RemoveDestroyedEntities(graphics);
}

void Scene::UpdateHeadless()
{
	THROW_OBJECT_STATE_ERROR_IF("Scene has meshes, which need Graphics, so it can't be updated headless", m_registry.Count<MeshComponent>() != 0);

	RemoveDestroyedEntities(nullptr);

	TransformSystem::Update(m_registry, m_changedEntities);

	// nothing collects the changes without rendering
	m_changedEntities.clear();

	m_debugDraw.EndFrame();
}

const std::vector<std::uint8_t>& Scene::GetVisibility(unsigned int cameraIndex) const
{
	if (const std::vector<std::uint8_t>* visibility = m_shadowViewCache.GetVisibility(cameraIndex))
		return *visibility;

	for (const View& view : m_views)
		if (view.valid && view.cameraIndex == cameraIndex)
			return view.visibility;

	THROW_INTERNAL_ERROR("Tried to use invalid camera index");
}

void Scene::InitializeCameraBuffer(Graphics& graphics, Pipeline& pipeline)
{
	DynamicConstantBuffer::ArrayDataInfo array = {};
	array.numElements = SceneLimits::maxCameraSlots;
	array.layout.Add<DynamicConstantBuffer::ElementType::Matrix>("view");
	array.layout.Add<DynamicConstantBuffer::ElementType::Matrix>("projection");

	DynamicConstantBuffer::Layout layout;
	layout.AddArray("cameraBuffers", array);

	DynamicConstantBuffer::Data bufferData(layout);

	m_cameraBuffer = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 1}}, true);

	pipeline.AddStaticResource("cameraBuffer", m_cameraBuffer);

	{
		// has to match velocityConstants of Velocity.hlsli
		DynamicConstantBuffer::Layout velocityLayout;

		for (const char* name : { "viewProjection", "previousViewProjection", "viewModelViewProjection",
			"previousViewModelViewProjection", "reprojection", "skyReprojection" })
			velocityLayout.Add<DynamicConstantBuffer::ElementType::Matrix>(name);

		velocityLayout.Add<DynamicConstantBuffer::ElementType::Float4>("previousCameraPosition");
		velocityLayout.Add<DynamicConstantBuffer::ElementType::Float4>("jitterAndSize");

		DynamicConstantBuffer::Data velocityData(velocityLayout);

		m_velocityBuffer = std::make_shared<CachedConstantBuffer>(graphics, velocityData,
			ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 4}, {ShaderVisibilityGraphic::PixelShader, 4}}, true);

		pipeline.AddStaticResource("velocityBuffer", m_velocityBuffer);
	}
}

void Scene::InitializeLightBuffers(Graphics& graphics, Pipeline& pipeline)
{
	// the slots are the registers in space 1 of Lighting.hlsli
	m_sceneLightingBuffer = std::make_shared<LightBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(SceneLightingData)), 1);
	m_pointLightBuffer = std::make_shared<LightBuffer>(graphics, 1, static_cast<unsigned int>(sizeof(PointLightData)), SceneLimits::maxPointLights);
	m_spotLightBuffer = std::make_shared<LightBuffer>(graphics, 2, static_cast<unsigned int>(sizeof(SpotLightData)), SceneLimits::maxSpotLights);

	pipeline.AddStaticResource("sceneLighting", m_sceneLightingBuffer);
	pipeline.AddStaticResource("lightBuffer", m_pointLightBuffer);
	pipeline.AddStaticResource("spotLightBuffer", m_spotLightBuffer);
}

void Scene::InitializeTransformBuffer(Graphics& graphics, Pipeline& pipeline)
{
	m_transformBuffer = std::make_shared<TransformBuffer>(graphics);

	pipeline.AddStaticResource("transformBuffer", m_transformBuffer);

	m_instancePropertiesBuffer = std::make_shared<InstancePropertiesBuffer>(graphics);

	pipeline.AddStaticResource("instancePropertiesBuffer", m_instancePropertiesBuffer);

	m_previousTransformBuffer = std::make_shared<TransformBuffer>(graphics, 4);

	pipeline.AddStaticResource("previousTransformBuffer", m_previousTransformBuffer);
}

void Scene::InitializeSkinBuffers(Graphics& graphics, Pipeline& pipeline)
{
	m_skinMatrixBuffer = std::make_shared<SkinMatrixBuffer>(graphics);
	m_skinOffsetBuffer = std::make_shared<SkinOffsetBuffer>(graphics);

	pipeline.AddStaticResource("skinMatrixBuffer", m_skinMatrixBuffer);
	pipeline.AddStaticResource("skinOffsetBuffer", m_skinOffsetBuffer);

	m_previousSkinMatrixBuffer = std::make_shared<SkinMatrixBuffer>(graphics, 5);

	pipeline.AddStaticResource("previousSkinMatrixBuffer", m_previousSkinMatrixBuffer);
}

void Scene::InitializeNewMaterials(Graphics& graphics)
{
	if (m_materials.size() == m_initializedMaterialCount)
		return;

	for (const auto& [key, material] : m_materials)
		material->InitializeGraphicResources(graphics, graphics.GetRenderer().GetPipeline());

	m_initializedMaterialCount = m_materials.size();
}

void Scene::RemoveDestroyedEntities(Graphics* graphics)
{
	std::vector<Entity> destroyed;

	m_registry.ForEach<DestroyedComponent>([&](Entity entity)
		{
			destroyed.push_back(entity);
		});

	if (destroyed.empty())
		return;

	// their particles live on in the particle system
	for (const Entity entity : destroyed)
		if (ParticleEffectComponent* effect = m_registry.TryGet<ParticleEffectComponent>(entity))
			m_particles.Detach(*effect);

	// jobs hold raw pointers to steps, so they go first, then the meshes, then the entities
	{
		std::vector<std::uint8_t> removedIndices(m_sceneIndices.GetCount(), 0);
		std::vector<unsigned int> releasedIndices;

		for (const Entity entity : destroyed)
		{
			MeshComponent* mesh = m_registry.TryGet<MeshComponent>(entity);

			if (mesh == nullptr)
				continue;

			// meshes which weren't initialized have no index and no jobs
			if (mesh->sceneIndex == UINT_MAX)
				continue;

			// the shadow views which saw it still hold that in their visibility
			if (MeshSystem::CastsShadow(*mesh))
				m_changedCasters.push_back(mesh->sceneIndex);

			removedIndices[mesh->sceneIndex] = 1;
			releasedIndices.push_back(mesh->sceneIndex);
		}

		if (!releasedIndices.empty())
		{
			graphics->GetRenderer().RemoveRenderData(removedIndices);

			// only after no job refers to them
			for (const unsigned int sceneIndex : releasedIndices)
			{
				m_skins.Release(sceneIndex);
				m_transformHistory.Release(sceneIndex);
				m_mirrored.Release(sceneIndex);
				m_instanceProperties.Release(sceneIndex);
				m_lods.Remove(sceneIndex);
				m_sceneIndices.Release(sceneIndex);
			}
		}
	}

	// GPU may still be using resources of the meshes. One at a time, so that releasing those of many entities spreads over frames
	for (const Entity entity : destroyed)
		if (MeshComponent* mesh = m_registry.TryGet<MeshComponent>(entity))
			graphics->GetFrameResourceDeleter()->DeleteResource(*graphics, std::move(*mesh));

	bool removesRoot = false;

	for (const Entity entity : destroyed)
	{
		const HierarchyComponent* hierarchy = m_registry.TryGet<HierarchyComponent>(entity);
		const Entity parent = hierarchy != nullptr ? hierarchy->parent : Entity();

		if (parent.IsNull())
			removesRoot = true;

		if (IsAlive(parent))
			std::erase(m_registry.Get<HierarchyComponent>(parent).children, entity);
	}

	for (const Entity entity : destroyed)
		m_registry.Destroy(entity);

	// one pass over all roots, erasing them one by one is too slow with many entities
	if (removesRoot)
		std::erase_if(m_rootEntities, [&](Entity entity) { return !m_registry.IsValid(entity); });

	m_hierarchyRevision++;

	// before initialization is finished there may be no active camera yet
	if (!m_activeCamera.IsNull() && !IsAlive(m_activeCamera))
		SetValidActiveCamera(graphics);
}

void Scene::UpdateCamerasAndLights(Graphics& graphics)
{
	CameraSystem::Update(graphics, m_registry, m_activeCamera, m_inspector.GetSelected(), m_activeCameraSwitched, m_forceChanged);

	LightSystem::Update(m_registry, m_forceChanged, m_activeCamera);
	LightSystem::GetShadowViews(m_registry, m_shadowViews);

	m_activeCameraSwitched = false;
	m_forceChanged = false;
}

void Scene::UploadCameraAndLightBuffers(Graphics& graphics)
{
	DynamicConstantBuffer::ArrayData cameraArray = m_cameraBuffer->GetData().GetArrayData("cameraBuffers");

	CameraSystem::WriteCameraBuffer(m_registry, cameraArray);
	CameraSystem::WriteViewModelCamera(GetActiveCameraComponent(), cameraArray);
	CameraSystem::WriteUnjitteredCamera(GetActiveCameraComponent(), cameraArray);
	LightSystem::WriteShadowCameras(m_shadowViews, cameraArray);
	LightSystem::WriteLighting(m_registry, m_activeCamera, m_environment, m_lighting);

	m_cameraBuffer->Update(graphics);

	UpdateVelocityConstants(graphics);

	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	m_sceneLightingBuffer->Update(graphics, commandList, &m_lighting.scene, 1);
	m_pointLightBuffer->Update(graphics, commandList, m_lighting.pointLights.data(), m_lighting.pointLights.size());
	m_spotLightBuffer->Update(graphics, commandList, m_lighting.spotLights.data(), m_lighting.spotLights.size());
}

void Scene::UpdateRenderTextureViews()
{
	m_frame++;
	m_renderTextureViews.clear();

	std::vector<Entity> cameras;
	std::vector<RenderViewSelection::Candidate> candidates;

	m_registry.ForEach<CameraComponent, CameraRenderTargetComponent>([&](Entity entity, const CameraComponent&, const CameraRenderTargetComponent& target)
		{
			if (!IsAlive(entity) || !target.enabled || !target.texture)
				return;

			cameras.push_back(entity);
			candidates.push_back({ m_registry.Get<IdComponent>(entity).id, target.updateInterval, target.lastUpdate, target.lastPlace });
		});

	for (const size_t index : RenderViewSelection::Select(candidates, m_frame, SceneLimits::maxRenderTextureViews))
	{
		CameraRenderTargetComponent& target = m_registry.Get<CameraRenderTargetComponent>(cameras[index]);
		target.lastUpdate = m_frame;
		target.lastPlace = m_renderTextureViews.size();

		RenderTextureView& view = m_renderTextureViews.emplace_back();
		view.camera = m_registry.Get<CameraComponent>(cameras[index]);
		view.texture = target.texture;

		// its slot in the camera buffer has the jitter of the window
		if (cameras[index] == m_activeCamera)
		{
			view.camera.cameraIndex = SceneLimits::unjitteredCameraSlot;
			view.camera.jitteredProjection = view.camera.projection;
		}

		LightSystem::WriteLighting(m_registry, cameras[index], m_environment, view.lighting);

		// the cascades were fitted to the active camera
		view.lighting.scene.cascadesByPosition = 1;
	}
}

void Scene::UpdateVelocityConstants(Graphics& graphics)
{
	if (!graphics.IsUpscaled())
	{
		m_cameraHistory.Clear();
		return;
	}

	const TemporalState& temporalState = graphics.GetTemporalState();
	const CameraComponent& camera = GetActiveCameraComponent();

	const CameraMotion motion = m_cameraHistory.Update(camera.view, camera.projection,
		CameraSystem::GetViewModelProjection(camera.settings), temporalState.resetHistory);

	DynamicConstantBuffer::Data& data = m_velocityBuffer->GetData();

	const auto set = [&](const char* name, const DirectX::XMMATRIX& matrix)
		{
			*data.Get<DynamicConstantBuffer::ElementType::Matrix>(name) = matrix;
		};

	set("viewProjection", motion.viewProjection);
	set("previousViewProjection", motion.previousViewProjection);
	set("viewModelViewProjection", motion.viewModelViewProjection);
	set("previousViewModelViewProjection", motion.previousViewModelViewProjection);
	set("reprojection", motion.reprojection);
	set("skyReprojection", motion.skyReprojection);

	const float width = static_cast<float>(graphics.GetRenderWidth());
	const float height = static_cast<float>(graphics.GetRenderHeight());

	*data.Get<DynamicConstantBuffer::ElementType::Float4>("previousCameraPosition") =
		{ motion.previousCameraPosition.x, motion.previousCameraPosition.y, motion.previousCameraPosition.z, 0.0f };
	*data.Get<DynamicConstantBuffer::ElementType::Float4>("jitterAndSize") =
		{ temporalState.jitter.x / width, temporalState.jitter.y / height, width, height };

	m_velocityBuffer->Update(graphics);
}

void Scene::UpdateGraphicResources(Graphics& graphics)
{
	graphics.GetGraphicsBufferAllocatorManager()->Update(graphics);

	graphics.GetDescriptorHeap().Update(graphics);
}

void Scene::InitializeNewMeshes(Graphics& graphics)
{
	Renderer& renderer = graphics.GetRenderer();

	InitializeNewMaterials(graphics);

	// view models are decided when a mesh is initialized, which only these two changes can make wrong
	if (const size_t viewModels = m_registry.Count<ViewModelComponent>(); viewModels != m_viewModelCount || (viewModels != 0 && m_hierarchyRevision != m_viewModelRevision))
	{
		MeshSystem::CheckViewModels(m_registry);

		m_viewModelCount = viewModels;
		m_viewModelRevision = m_hierarchyRevision;
	}

	if (const size_t lods = m_registry.Count<LodComponent>(); lods != m_lodCount)
	{
		MeshSystem::CheckLevelsOfDetail(m_registry);

		m_lodCount = lods;
	}

	if (!MeshSystem::InitializeNewMeshes(graphics, *this, m_sceneIndices, m_changedEntities, m_lods, m_newMeshMilliseconds))
		return;

	renderer.AssignNewJobsToPasses();

	renderer.InitializeJobs(graphics);
}

void Scene::UpdateTransformBuffer(Graphics& graphics)
{
	MeshSystem::CollectChanges(m_registry, m_changedEntities, m_sceneIndices.GetCount(), m_transforms, m_bounds, m_changedIndices, m_changedCasters, &m_lods, &m_mirrored);
	m_changedEntities.clear();

	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	m_transformBuffer->Update(graphics, commandList, m_transforms, m_changedIndices);

	if (!graphics.IsUpscaled())
	{
		m_transformHistory.Clear();
		return;
	}

	if (graphics.GetTemporalState().resetHistory)
		m_transformHistory.Reset(m_transforms);
	else
		m_transformHistory.EndFrame(m_transforms, m_changedIndices);

	m_previousTransformBuffer->Update(graphics, commandList, m_transformHistory.GetPrevious(), m_transformHistory.GetUploads());
}

void Scene::UpdateInstanceProperties(Graphics& graphics)
{
	m_instanceProperties.BeginFrame(m_sceneIndices.GetCount());

	m_registry.ForEach<InstancePropertiesComponent, MeshComponent>([&](Entity, const InstancePropertiesComponent& properties, const MeshComponent& mesh)
		{
			if (mesh.initialized)
				m_instanceProperties.Set(mesh.sceneIndex, properties);
		});

	m_instanceProperties.EndFrame();

	m_instancePropertiesBuffer->Update(graphics, graphics.GetRenderer().GetPipeline().GetGraphicCommandList(), m_instanceProperties);
}

void Scene::UpdateSkinBuffers(Graphics& graphics)
{
	const bool isUpscaled = graphics.IsUpscaled();
	const bool isHistoryReset = graphics.GetTemporalState().resetHistory;

	// settles what moved in the last frame, before the transforms and matrices of this one are written
	if (isUpscaled && !isHistoryReset)
	{
		m_transformHistory.BeginFrame(m_transforms);
		m_skins.BeginHistoryFrame();
	}

	m_registry.ForEach<SkinComponent, MeshComponent>([&](Entity, const SkinComponent& skin, MeshComponent& mesh)
		{
			if (!mesh.initialized)
				return;

			if (m_skins.Set(mesh.sceneIndex, skin.matrices, skin.palette.size(), skin.revision))
			{
				m_transformHistory.MarkMoved(mesh.sceneIndex);

				// a new pose has to redraw shadows, also when the box stays the same
				if (MeshSystem::CastsShadow(mesh))
					m_changedCasters.push_back(mesh.sceneIndex);
			}

			// initialization of the mesh, after the animation of this frame, has set the box of the bind pose
			if (mesh.boundingBoxChanged && skin.revision != 0)
				mesh.boundingBox = skin.boundingBox;
		});

	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	m_skinMatrixBuffer->Update(graphics, commandList, m_skins.GetMatrices(), m_skins.GetChangedMatrices());
	m_skinOffsetBuffer->Update(graphics, commandList, m_skins.GetOffsets(), m_skins.GetChangedOffsets());

	if (!isUpscaled)
		m_skins.ClearHistory();
	else
	{
		if (isHistoryReset)
			m_skins.ResetHistory();

		m_previousSkinMatrixBuffer->Update(graphics, commandList, m_skins.GetPreviousMatrices(), m_skins.GetChangedPreviousMatrices());
	}

	m_skins.ClearChanges();
}

void Scene::UpdateParticles(Graphics& graphics, float deltaTime)
{
	const CameraComponent& camera = GetActiveCameraComponent();

	ParticleView view;
	view.frustum = camera.frustum;
	DirectX::XMStoreFloat3(&view.position, DirectX::XMMatrixInverse(nullptr, camera.view).r[3]);

	std::vector<Entity> finished;

	{
		CPUProfilerScope profilerScope(graphics.GetProfiler().GetCPUProfiler(), "Simulate");

		m_particles.Update(m_registry, deltaTime, view, finished);
	}

	for (const Entity entity : finished)
		DestroyEntity(entity);

	graphics.GetRenderer().PrepareParticles(graphics, *this);
}

const std::vector<BoundingBox>& Scene::GetWorldBounds() const
{
	return m_bounds;
}

const std::uint8_t* Scene::GetMirroredFlags() const
{
	return m_mirrored.GetFlags();
}

const std::uint8_t* Scene::GetLevelBits() const
{
	return m_lods.GetLevelBits();
}

std::optional<unsigned int> Scene::GetLevelOfDetail(Entity entity) const
{
	const MeshComponent* mesh = m_registry.TryGet<MeshComponent>(entity);

	if (mesh == nullptr || mesh->sceneIndex == UINT_MAX)
		return std::nullopt;

	return m_lods.GetLevel(mesh->sceneIndex);
}

void Scene::UpdateLevelsOfDetail()
{
	if (m_lods.GetCount() == 0)
		return;

	const CameraComponent& camera = GetActiveCameraComponent();

	LevelOfDetail::View view;
	DirectX::XMStoreFloat3(&view.position, DirectX::XMMatrixInverse(nullptr, camera.view).r[3]);
	view.projectionScale = DirectX::XMVectorGetY(camera.projection.r[1]);

	m_lods.Update(view, m_changedCasters);
}

void Scene::UpdateVisibility()
{
	m_views.resize(1 + m_renderTextureViews.size());

	{
		const CameraComponent& camera = GetActiveCameraComponent();

		UpdateView(m_views[0], camera.cameraIndex, camera.frustum);
	}

	m_shadowViewCache.Update(m_shadowViews, m_bounds, m_changedIndices, m_changedCasters);

	for (size_t i = 0; i < m_renderTextureViews.size(); i++)
	{
		const CameraComponent& camera = m_renderTextureViews[i].camera;

		UpdateView(m_views[1 + i], camera.cameraIndex, camera.frustum);
	}

	m_changedIndices.clear();
	m_changedCasters.clear();
}

void Scene::UpdateView(View& view, unsigned int cameraIndex, const Frustum& frustum)
{
	// camera slots can move without the frustum changing
	view.cameraIndex = cameraIndex;
	view.visibility.resize(m_bounds.size());

	if (!view.valid || view.frustum != frustum)
	{
		view.frustum = frustum;
		view.valid = true;

		for (size_t i = 0; i < m_bounds.size(); i++)
			view.visibility[i] = view.frustum.HasInside(m_bounds[i]);
	}
	else
	{
		for (const unsigned int i : m_changedIndices)
			view.visibility[i] = view.frustum.HasInside(m_bounds[i]);
	}
}

void Scene::SetValidActiveCamera(Graphics* graphics)
{
	if (IsAlive(m_activeCamera))
		return;

	m_activeCamera = {};

	for (const Entity entity : GetEntitiesByAge<CameraComponent>(m_registry))
		if (IsAlive(entity))
		{
			SetActiveCamera(entity);
			return;
		}

	if (graphics != nullptr)
		SetActiveCamera(EntityFactory::CreateCamera(*graphics, *this));
}
