#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Bindables/ConstantBuffer.h"

#include "Ecs/Registry.h"
#include "Ecs/SystemScheduler.h"
#include "Physics/PhysicsTypes.h"
#include "Audio/AudioGeometry.h"
#include "Audio/AudioReverbVolume.h"
#include "Audio/AudioSource.h"

#include "Material.h"
#include "SceneInspector.h"
#include "SceneIndexAllocator.h"
#include "SkinMatrixStorage.h"
#include "Scene/MirroredObjects.h"
#include "TransformHistory.h"
#include "InstancePropertiesStorage.h"
#include "CameraHistory.h"
#include "SceneLimits.h"
#include "TimerScheduler.h"
#include "Coroutine.h"
#include "CoroutineScheduler.h"
#include "PostProcessSettings.h"
#include "DebugDraw.h"
#include "LightData.h"
#include "TerrainSettings.h"
#include "RenderTextureView.h"
#include "Systems/LightSystem.h"
#include "Systems/LodSelection.h"
#include "Systems/ParticleSystem.h"
#include "Systems/AnimationSystem.h"
#include "Systems/ShadowViewCache.h"

#include <unordered_set>

class AudioClip;
struct SceneLoadContext;
class AudioSystem;
class Input;
class Graphics;
class PhysicsWorld;
struct CameraComponent;
class CommandList;
struct PhysicsComponent;
struct AudioSourceComponent;
struct AudioGeometryComponent;
struct AudioReverbVolumeComponent;
struct TerrainComponent;
struct TerrainTileData;
class TransformBuffer;
class InstancePropertiesBuffer;
class SkinMatrixBuffer;
class SkinOffsetBuffer;
class LightBuffer;

class JobSystem;

// what the next new entities get as their id and as the number behind their name
struct SceneNumbering
{
	std::uint64_t nextId = 0;
	std::unordered_map<std::string, unsigned int> names; // entities ever created with the name
};

class Scene
{
	friend class SceneFile;
	friend class SceneContent;

public: // entities
	Registry& GetRegistry();
	const Registry& GetRegistry() const;

	// with name, transform and hierarchy
	Entity CreateEntity(std::string name);

	// marks the entity and its children, they are removed at the start of the next Update
	void DestroyEntity(Entity entity);

	// false from the moment of destroying
	bool IsAlive(Entity entity) const;

	// null parent detaches
	void SetParent(Entity child, Entity parent);

	// entities without parent, oldest first. May include entities marked as destroyed until the next Update
	const std::vector<Entity>& GetRootEntities();

	// changes when entities are created, removed or get another parent
	std::uint64_t GetHierarchyRevision() const;

	std::string GetDisplayName(Entity entity) const;

	// renames with the index of a new entity of that name, or with the given one, such as to take a rename back
	void SetName(Entity entity, std::string name, std::optional<unsigned int> nameIndex = std::nullopt);
	// new names are counted from the start again, for a scene without entities such as a new one of an editor
	void ResetNameCounters();
	// for tools which add entities beside those of the scene, such as an editor which shows neighbour regions: set back
	// afterwards, so that the entities of the scene are numbered as if those were never there. Ids have to stay unique
	SceneNumbering GetNumbering() const;
	void SetNumbering(SceneNumbering numbering);

	// oldest entity with the display name, null if there is none
	Entity FindEntity(const std::string& name) const;

public: // systems
	void AddSystem(UpdateStage stage, std::string name, std::function<void(Scene&, float)> function);
	void RunSystems(UpdateStage stage, float deltaTime);
	const SystemScheduler& GetSystemScheduler() const;

public: // cameras and lights
	Entity GetActiveCamera() const;
	CameraComponent& GetActiveCameraComponent();
	void SetActiveCamera(Entity camera);

	void UpdateFreeCamera(const Input& input, bool isCursorLocked, float deltaTime);

	// for camera cuts and teleports: the next frame has nothing in common with the one before, for the upscaler
	void ResetTemporalHistory();

	// views of the shadow maps of this frame, in the order of their camera slots
	const std::vector<ShadowView>& GetShadowViews() const;

	unsigned int GetPointLightCount() const;

	// cameras which draw into their render texture in this frame
	const std::vector<RenderTextureView>& GetRenderTextureViews() const;

	// for the renderer: the light buffers hold the lights as that view sees them, until RestoreLighting
	void UploadViewLighting(Graphics& graphics, size_t view);
	void RestoreLighting(Graphics& graphics);

	// ambient light, fog and sky
	SceneEnvironment& GetEnvironment();

	// of the picture of the active camera
	PostProcessSettings& GetPostProcess();

	// lines and shapes for debugging
	DebugDraw& GetDebugDraw() { return m_debugDraw; }

public:
	// with one, loading models, prefabs and scenes runs what takes long in its jobs and waits for them. Applications set
	// theirs. It has to outlive the loads
	void SetJobSystem(JobSystem* jobs);
	JobSystem* GetJobSystem() const;

public: // assets
	// materials of models are not saved with the scene, since the model brings them again
	void AddMaterial(std::string name, std::shared_ptr<Material> material, bool isFromModel = false);
	// only what is saved of a material, for scenes which are loaded and saved without a GPU
	void AddMaterialData(std::string name, MaterialData data);
	// of the materials which are saved, sorted by name
	const std::map<std::string, MaterialData>& GetMaterialData() const;

	std::shared_ptr<Material> GetMaterial(const std::string& name);
	bool HasMaterial(const std::string& name) const;

	// of the materials and of what is saved of materials
	std::unordered_set<std::string> GetMaterialNames() const;

public: // materials which change, see SceneMaterials.cpp and MaterialAccess for an editor
	// puts a material made of the data in place of the one of that name, or adds it, and it is saved with the scene. All
	// meshes show it from the next update on. Values alone only write constants. Empty, or why the old one stays
	std::string ReplaceMaterial(const SceneLoadContext& context, const std::string& name, MaterialData data);
	// what the material is made of now, also of one of a model which was made here. Nothing if the scene has none
	std::optional<MaterialData> FindMaterialData(const std::string& name) const;
	// the entities follow. The new name has to be free
	void RenameMaterial(const std::string& name, const std::string& newName);
	// no entity may use it anymore. graphics is nullptr without a GPU
	void RemoveMaterial(Graphics* graphics, const std::string& name);

public:
	// removes those of the names which no entity has in its MaterialComponent, and takes them out of 'names'.
	// Who holds one of them keeps it. graphics is nullptr without a GPU
	void ReleaseUnusedMaterials(Graphics* graphics, std::unordered_set<std::string>& names);

	// time which an update takes at most for the meshes which can wait, such as those of regions which are created in
	// steps. The others are initialized in the update after their creation, however many there are
	void SetNewMeshBudget(double milliseconds);

	// also those which can wait are initialized in the next update, such as for the end of a loading screen
	void InitializeAllNewMeshesAtOnce();

	// returns the root entity of the model, null for .fbx files
	Entity AddModelFromFile(Graphics& graphics, const char* path, float scale = 1.0f);

	// several copies of one model, which reads the file once. Returns their root entities
	std::vector<Entity> AddModelsFromFile(Graphics& graphics, const char* path, float scale, unsigned int count);

	// the same without Graphics, such as on a server: the entities get no meshes, everything else is the same
	Entity AddModelFromFile(const char* path, float scale = 1.0f);
	std::vector<Entity> AddModelsFromFile(const char* path, float scale, unsigned int count);

public:
	// starts initialization state in pipeline, allows copying GPU resources and performing GPU operations
	void BeginInitialization(Graphics& graphics);

	// ends initialization state in pipeline
	void FinishInitialization(Graphics& graphics);

	void OnResize(unsigned int width, unsigned int height);

public: // physics
	// position, rotation and user data of the description are taken from the entity. Transform scale does not affect the collider
	PhysicsComponent& AddPhysicsBody(Entity entity, PhysicsWorld& world, PhysicsBodyDescription description);

	void StorePhysicsPoses();

	// writes poses of bodies into transforms of their entities, alpha interpolates between the last two steps
	void ApplyPhysicsPoses(float alpha);

	// bodies go to the entities whose transforms were changed since the last applied poses, and keep their velocities.
	// For updates without simulation, such as of an editor: before bodies are asked or saved in the frame of the change
	void MoveBodiesToEntities();

public: // terrain
	// one tile per entity, whose position is the corner of the tile, see TerrainComponent. Throws if the tile is not valid
	TerrainComponent& AddTerrain(Entity entity, std::shared_ptr<const TerrainTileData> tile);

	// how all tiles are drawn
	TerrainSettings& GetTerrainSettings();

public: // particles
	// one effect per entity, which it follows. Simulated by Update, never by UpdateHeadless
	ParticleEffectComponent& AddParticleEffect(Entity entity, ParticleEffectDescription description);

	// an entity of its own at the position, destroyed when its last particle is gone
	Entity SpawnParticleEffect(ParticleEffectDescription description, DirectX::XMFLOAT3 position);

	ParticleSystem& GetParticleSystem();

public: // animation
	// advances animators and moves their skins and attachments, then hands the events they fired to the handler.
	// Before Late systems and Update
	void UpdateAnimations(float deltaTime);

	// those of the last UpdateAnimations, by the age of their entities
	const std::vector<SceneAnimationEvent>& GetAnimationEvents() const;

	// called for each of them after all animators are updated, so it may create and destroy entities. Events of an entity
	// which an earlier call destroyed are left out. One handler, an empty function removes it
	void SetAnimationEventHandler(std::function<void(const SceneAnimationEvent&)> handler);

public: // audio
	// one source per entity. The pose of the source is taken from the entity, it is not started
	AudioSourceComponent& AddAudioSource(Entity entity, AudioSystem& audio, std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description = {});

	// vertices are in the space of the entity. The pose is taken from the entity, later changes of scale don't affect the geometry
	AudioGeometryComponent& AddAudioGeometry(Entity entity, AudioSystem& audio, AudioMeshDescription description);
	// the same with triangles which several entities share
	AudioGeometryComponent& AddAudioGeometry(Entity entity, AudioSystem& audio, std::shared_ptr<const AudioGeometryMesh> mesh, const AudioMaterial& material, bool isMovable);

	// pose is taken from the entity, scale is ignored
	AudioReverbVolumeComponent& AddAudioReverbVolume(Entity entity, AudioSystem& audio, AudioReverbVolumeDescription description = {});

	// moves the listener to the active camera and audio objects to their entities, then updates the system. Needs updated transforms
	void UpdateAudio(AudioSystem& audio, float deltaTime);

	// the next UpdateAudio moves the listener without Doppler, for a jump of the active camera. Switching cameras does that by itself
	void TeleportListener();

public: // timers and coroutines
	void SetTimeScale(float timeScale);
	float GetTimeScale() const noexcept;

	TimerHandle SetTimeout(float delay, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetTimeout(Entity owner, float delay, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetInterval(float interval, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetInterval(Entity owner, float interval, std::move_only_function<void()> callback, bool isRealtime = false);
	bool CancelTimer(TimerHandle handle);
	void CancelTimers(Entity owner);
	void CancelAllTimers();
	bool IsTimerActive(TimerHandle handle) const;
	TimerHandle DestroyAfter(Entity entity, float delay, bool isRealtime = false);

	CoroutineHandle StartCoroutine(Coroutine coroutine);
	CoroutineHandle StartCoroutine(Entity owner, Coroutine coroutine);
	bool StopCoroutine(CoroutineHandle handle);
	void StopCoroutines(Entity owner);
	void StopAllCoroutines();
	bool IsCoroutineRunning(CoroutineHandle handle) const;

	TimerScheduler& GetTimerScheduler();
	const TimerScheduler& GetTimerScheduler() const;
	CoroutineScheduler& GetCoroutineScheduler();
	const CoroutineScheduler& GetCoroutineScheduler() const;

	void UpdateFixedCoroutines(float fixedDeltaTime);
	void UpdateTimersAndCoroutines(float deltaTime);
	void UpdateEndOfFrameCoroutines();

public:
	void DrawObjectInspector(Graphics& graphics);

	// 'deltaTime' advances the particles
	void Update(Graphics& graphics, float deltaTime = 0.0f);

	// update of a scene without Graphics, which can't have meshes: removes destroyed entities and updates transforms
	void UpdateHeadless();

	// removes every entity at once and creates no camera in their place, so that a scene can be loaded as into a new one.
	// Materials and settings stay. Needs the Graphics which made the meshes, null for a scene without.
	// With Graphics there has to be an active camera again before the next update, as a loaded scene brings one
	void RemoveAllEntities(Graphics* graphics);

	// indexed by MeshComponent::sceneIndex. Only for the active camera, the slots of the shadow views and the render texture views
	const std::vector<std::uint8_t>& GetVisibility(unsigned int cameraIndex) const;

	// chosen level of detail of objects with a LodComponent, by MeshComponent::sceneIndex. See LodSelection
	const std::uint8_t* GetLevelBits() const;

	// not 0 for scene indices whose world transform mirrors, nullptr while there are none. See MirroredObjects
	const std::uint8_t* GetMirroredFlags() const;

	// of the object, empty without levels. The count of levels if it is culled
	std::optional<unsigned int> GetLevelOfDetail(Entity entity) const;

	// world space boxes of the meshes, indexed like the visibility
	const std::vector<BoundingBox>& GetWorldBounds() const;

	// whether the last frame is kept for motion vectors, which is while the scene is upscaled
	bool HasMotionHistory() const;

	// not 0 for scene indices whose transform or skin pose moved in this frame
	const std::vector<std::uint8_t>& GetMovedIndices() const;

private:
	// what one camera sees, kept between frames
	struct View
	{
		unsigned int cameraIndex = 0;
		Frustum frustum = {};
		std::vector<std::uint8_t> visibility; // flag for each scene index
		bool valid = false;
	};

private: // initialization
	void InitializeCameraBuffer(Graphics& graphics, Pipeline& pipeline);

	void InitializeLightBuffers(Graphics& graphics, Pipeline& pipeline);

	void InitializeTransformBuffer(Graphics& graphics, Pipeline& pipeline);

	void InitializeSkinBuffers(Graphics& graphics, Pipeline& pipeline);

	void InitializeNewMaterials(Graphics& graphics);

private: // update
	// graphics is nullptr without a GPU
	void RemoveDestroyedEntities(Graphics* graphics);

	void UpdateCamerasAndLights(Graphics& graphics);

	void UploadCameraAndLightBuffers(Graphics& graphics);

	// chooses the cameras which draw into their render texture in this frame
	void UpdateRenderTextureViews();
	void UpdateVelocityConstants(Graphics& graphics);

	// resources that need to be initialized using compute shaders, eg. mip maps for textures
	void UpdateGraphicResources(Graphics& graphics);

	void InitializeNewMeshes(Graphics& graphics);

	void UpdateTransformBuffer(Graphics& graphics);

	void UpdateInstanceProperties(Graphics& graphics);

	// uploads skinning matrices of changed skins and sets their boxes, before the transforms are collected
	void UpdateSkinBuffers(Graphics& graphics);

	// simulates the effects for the active camera and hands the visible ones to the renderer
	void UpdateParticles(Graphics& graphics, float deltaTime);

	// chooses the levels of detail for the active camera, before the visibility
	void UpdateLevelsOfDetail();

	void UpdateVisibility();

	// tests everything if the frustum differs from the last one, otherwise only changed objects
	void UpdateView(View& view, unsigned int cameraIndex, const Frustum& frustum);

private: // helpers
	// ids have to grow, the counters move past them
	Entity AddEntity(std::string name, std::uint64_t id, unsigned int nameIndex);

	// gives a handle of the registry what every entity has. The id may be older than those of entities which are there
	void SetUpEntity(Entity entity, std::string name, std::uint64_t id, unsigned int nameIndex);

	// without graphics no camera is created, so there may be none afterwards
	void SetValidActiveCamera(Graphics* graphics);

private:
	Registry m_registry;
	SystemScheduler m_systemScheduler;
	SceneInspector m_inspector;
	ParticleSystem m_particles;

	std::uint64_t m_nextId = 0;
	std::unordered_map<std::string, unsigned int> m_nameCounters; // entities ever created with the name

	// kept up to date, since finding and sorting the roots is too slow to do every frame
	std::vector<Entity> m_rootEntities; // entities without parent, oldest first
	bool m_rootOrderOutdated = false;
	std::uint64_t m_hierarchyRevision = 0;

	Entity m_activeCamera;
	bool m_activeCameraSwitched = false;
	Entity m_listenerCamera; // the camera the listener was at during the last UpdateAudio
	bool m_isListenerTeleported = false;
	bool m_forceChanged = true; // cameras and lights count as changed in the next update

	std::vector<View> m_views; // active camera, then the render texture views
	std::vector<ShadowView> m_shadowViews;
	ShadowViewCache m_shadowViewCache; // visibility of the shadow views
	std::vector<RenderTextureView> m_renderTextureViews;
	std::uint64_t m_frame = 0; // updates, for the intervals of render textures

	LodSelection m_lods;
	size_t m_lodCount = 0; // of the last check of the LodComponents

	// of the last check of the view models
	size_t m_viewModelCount = 0;
	std::uint64_t m_viewModelRevision = 0;

	SceneEnvironment m_environment;
	TerrainSettings m_terrainSettings;
	PostProcessSettings m_postProcess;
	DebugDraw m_debugDraw;
	LightingData m_lighting; // kept to reuse the memory
	std::shared_ptr<LightBuffer> m_sceneLightingBuffer;
	std::shared_ptr<LightBuffer> m_pointLightBuffer;
	std::shared_ptr<LightBuffer> m_spotLightBuffer;
	std::shared_ptr<CachedConstantBuffer> m_cameraBuffer;
	std::shared_ptr<TransformBuffer> m_transformBuffer;
	SceneIndexAllocator m_sceneIndices; // of meshes, into the transform buffer
	InstancePropertiesStorage m_instanceProperties;
	std::shared_ptr<InstancePropertiesBuffer> m_instancePropertiesBuffer;

	SkinMatrixStorage m_skins;
	std::shared_ptr<SkinMatrixBuffer> m_skinMatrixBuffer;
	std::shared_ptr<SkinOffsetBuffer> m_skinOffsetBuffer;

	// for motion vectors, only kept while upscaled
	TransformHistory m_transformHistory;
	CameraHistory m_cameraHistory;
	std::shared_ptr<TransformBuffer> m_previousTransformBuffer;
	std::shared_ptr<SkinMatrixBuffer> m_previousSkinMatrixBuffer;
	std::shared_ptr<CachedConstantBuffer> m_velocityBuffer;
	bool m_resetTemporalHistory = false; // for the next update

	// indexed by scene index
	std::vector<DirectX::XMMATRIX> m_transforms;
	std::vector<BoundingBox> m_bounds; // world space, for culling
	MirroredObjects m_mirrored;

	std::vector<SceneAnimationEvent> m_animationEvents;
	std::function<void(const SceneAnimationEvent&)> m_animationEventHandler;

	std::vector<Entity> m_changedEntities; // moved or with a new bounding box, until collected
	std::vector<unsigned int> m_changedIndices; // scene indices written in this update
	std::vector<unsigned int> m_changedCasters; // of casters which moved, changed their pose, were added or removed

	std::unordered_map<std::string, std::shared_ptr<Material>> m_materials;
	JobSystem* m_pJobs = nullptr;
	std::map<std::string, MaterialData> m_materialData; // see AddMaterial
	size_t m_initializedMaterialCount = 0;
	double m_newMeshMilliseconds = 1.5; // see SetNewMeshBudget
	float m_shaderTime = 0.0f; // input.time of surface shaders

	float m_timeScale = 1.0f;
	TimerScheduler m_timerScheduler;
	CoroutineScheduler m_coroutineScheduler;
};
