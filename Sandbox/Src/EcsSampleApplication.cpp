#include "EcsSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Physics/PhysicsShape.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

namespace
{
	constexpr float fountainInterval = 0.2f;
	constexpr float fountainLifetime = 4.0f;
	constexpr float massCreationDuration = 100.5f;
	constexpr unsigned int massCreationCount = 100000;

	// cameras above this would leave too few slots for the maximum number of lights
	constexpr unsigned int maxCameraCount = SceneLimits::maxCameraSlots - 6 * SceneLimits::maxPointLights;

	const DirectX::XMFLOAT3 fountainPosition = { 6.0f, 0.6f, 1.0f };
	const DirectX::XMFLOAT3 mainLightPosition = { -3.0f, 9.0f, -8.0f };
	const DirectX::XMFLOAT3 mainLightColor = { 110.0f, 103.0f, 95.0f };
	const DirectX::XMFLOAT3 bodyCheckPosition = { 0.0f, 100.0f, 0.0f };

	constexpr float bodyCheckRadius = 0.5f;

	bool IsNear(DirectX::XMFLOAT3 first, DirectX::XMFLOAT3 second)
	{
		return std::abs(first.x - second.x) < 0.001f && std::abs(first.y - second.y) < 0.001f && std::abs(first.z - second.z) < 0.001f;
	}
}

void EcsSampleApplication::InitializeScene()
{
	EntityFactory::CreateCamera(graphics, scene, { 0.0f, 6.0f, -13.0f });
	EntityFactory::CreatePointLight(graphics, scene, mainLightPosition, mainLightColor);

	CreateMaterials();

	// ground
	{
		const Entity ground = EntityFactory::CreateCube(graphics, scene, "ecsGround", { 30.0f, 1.0f, 24.0f }, { 0.0f, -0.5f, 4.0f }, EntityFactory::noRotation, "Ground");

		PhysicsBodyDescription description;
		description.shape = PrimitiveMesh::GetPhysicsShape(scene.GetRegistry().Get<PrimitiveComponent>(ground).description);
		description.motionType = PhysicsMotionType::Static;

		scene.AddPhysicsBody(ground, *physics, description);
	}

	CreateSolarSystem();
	CreateBobbingCubes();
	AddSystems();

	RunImmediateChecks();
}

void EcsSampleApplication::CreateMaterials()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("ecsGround", { 0.42f, 0.44f, 0.48f }, 0.85f, 0.0f);
	add("ecsSun", { 1.0f, 0.72f, 0.25f }, 0.4f, 0.6f);
	add("ecsPlanet", { 0.1f, 0.3f, 0.8f }, 0.5f, 0.0f);
	add("ecsMoon", { 0.75f, 0.75f, 0.72f }, 0.7f, 0.0f);
	add("ecsBox", { 0.12f, 0.65f, 0.2f }, 0.45f, 0.0f);
	add("ecsFountainRed", { 0.95f, 0.15f, 0.1f }, 0.3f, 0.6f);
	add("ecsFountainCyan", { 0.05f, 0.75f, 0.75f }, 0.4f, 0.0f);
	add("ecsStress", { 0.85f, 0.25f, 0.45f }, 0.35f, 0.0f);
}

void EcsSampleApplication::CreateSolarSystem()
{
	Registry& registry = scene.GetRegistry();

	// an entity without a mesh, everything orbits because it spins
	const Entity pivot = scene.CreateEntity("Solar system");
	registry.Get<TransformComponent>(pivot).SetPosition({ 0.0f, 4.0f, 6.0f });
	registry.Add<SpinComponent>(pivot).speed = 0.4f;

	// positions of children are relative to their parent
	const Entity sun = EntityFactory::CreateSphere(graphics, scene, "ecsSun", 1.8f, { 0.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "Sun");
	scene.SetParent(sun, pivot);

	for (unsigned int i = 0; i < 3; i++)
	{
		const float distance = 2.2f + 1.5f * float(i);

		const Entity planet = EntityFactory::CreateSphere(graphics, scene, "ecsPlanet", 0.7f, { distance, 0.0f, 0.0f }, EntityFactory::noRotation, "Planet");
		scene.SetParent(planet, pivot);
		registry.Add<SpinComponent>(planet).speed = 1.5f + float(i);

		const Entity moon = EntityFactory::CreateSphere(graphics, scene, "ecsMoon", 0.25f, { 0.7f, 0.0f, 0.0f }, EntityFactory::noRotation, "Moon");
		scene.SetParent(moon, planet);
	}
}

void EcsSampleApplication::CreateBobbingCubes()
{
	for (unsigned int i = 0; i < 4; i++)
	{
		const DirectX::XMFLOAT3 position = { -8.0f + 1.4f * float(i), 1.6f, 0.0f };

		const Entity cube = EntityFactory::CreateCube(graphics, scene, "ecsBox", { 0.8f, 0.8f, 0.8f }, position, EntityFactory::noRotation, "Bobbing cube");

		BobComponent& bob = scene.GetRegistry().Add<BobComponent>(cube);
		bob.origin = position;
		bob.time = 0.7f * float(i);
	}
}

void EcsSampleApplication::AddSystems()
{
	scene.AddSystem(UpdateStage::Fixed, "Stage order (fixed)", [this](Scene&, float) { m_stageOrder.fixedSystem = ++m_stageSequence; });
	scene.AddSystem(UpdateStage::Fixed, "Lifetime", [this](Scene& targetScene, float deltaTime) { UpdateLifetimes(targetScene, deltaTime); });
	scene.AddSystem(UpdateStage::Fixed, "Fountain", [this](Scene&, float deltaTime) { UpdateFountain(deltaTime); });

	scene.AddSystem(UpdateStage::Normal, "Stage order (normal)", [this](Scene&, float) { m_stageOrder.normalSystem = ++m_stageSequence; });
	scene.AddSystem(UpdateStage::Normal, "Spin", [this](Scene& targetScene, float deltaTime) { UpdateSpin(targetScene, deltaTime); });
	scene.AddSystem(UpdateStage::Normal, "Bob", [this](Scene& targetScene, float deltaTime) { UpdateBob(targetScene, deltaTime); });

	scene.AddSystem(UpdateStage::Late, "Stage order (late)", [this](Scene&, float) { m_stageOrder.lateSystem = ++m_stageSequence; });
}

void EcsSampleApplication::UpdateLifetimes(Scene& targetScene, float deltaTime)
{
	targetScene.GetRegistry().ForEach<LifetimeComponent>([&](Entity entity, LifetimeComponent& lifetime)
		{
			lifetime.remaining -= deltaTime;

			if (lifetime.remaining <= 0.0f)
				targetScene.DestroyEntity(entity);
		});
}

void EcsSampleApplication::UpdateFountain(float deltaTime)
{
	if (!m_fountainEnabled)
		return;

	m_fountainTime += deltaTime;

	if (m_fountainTime < fountainInterval)
		return;

	m_fountainTime -= fountainInterval;

	const bool isCube = m_fountainCount % 2 == 0;
	const float direction = 2.4f * float(m_fountainCount); // roughly the golden angle
	m_fountainCount++;

	const Entity entity = isCube
		? EntityFactory::CreateCube(graphics, scene, "ecsFountainRed", { 0.45f, 0.45f, 0.45f }, fountainPosition, EntityFactory::noRotation, "Fountain cube")
		: EntityFactory::CreateSphere(graphics, scene, "ecsFountainCyan", 0.5f, fountainPosition, EntityFactory::noRotation, "Fountain ball");

	Registry& registry = scene.GetRegistry();

	PhysicsBodyDescription description;
	description.shape = PrimitiveMesh::GetPhysicsShape(registry.Get<PrimitiveComponent>(entity).description);
	description.motionType = PhysicsMotionType::Dynamic;
	description.mass = 1.0f;

	PhysicsComponent& component = scene.AddPhysicsBody(entity, *physics, description);
	component.body->AddImpulse({ 1.8f * std::cos(direction), 7.0f, 1.8f * std::sin(direction) });

	registry.Add<LifetimeComponent>(entity).remaining = fountainLifetime;
	registry.Add<SpawnedComponent>(entity);
}

void EcsSampleApplication::UpdateSpin(Scene& targetScene, float deltaTime)
{
	targetScene.GetRegistry().ForEach<SpinComponent, TransformComponent>([&](Entity, SpinComponent& spin, TransformComponent& transform)
		{
			spin.angle = std::fmod(spin.angle + spin.speed * deltaTime, DirectX::XM_2PI);

			transform.SetQuaternionRotation(DirectX::XMQuaternionRotationRollPitchYaw(0.0f, spin.angle, 0.0f));
		});
}

void EcsSampleApplication::UpdateBob(Scene& targetScene, float deltaTime)
{
	targetScene.GetRegistry().ForEach<BobComponent, TransformComponent>([&](Entity, BobComponent& bob, TransformComponent& transform)
		{
			bob.time += deltaTime;

			transform.SetPosition({ bob.origin.x, bob.origin.y + bob.amplitude * std::sin(bob.speed * bob.time), bob.origin.z });
		});
}

void EcsSampleApplication::OnFixedUpdate(float fixedDeltaTime)
{
	m_stageOrder.fixedHook = ++m_stageSequence;
}

void EcsSampleApplication::OnUpdate(float deltaTime)
{
	m_stageOrder.updateHook = ++m_stageSequence;

	if (m_frameCount == 0)
		BeginDeferredChecks();
	else if (m_frameCount == 1)
		FinishDeferredChecks();
	else
	{
		// its entity was destroyed in the previous frame
		if (m_frameCount == 2)
			SetCheck(check_body, m_bodyFound && physics->OverlapSphere(bodyCheckPosition, bodyCheckRadius).empty());

		UpdateMassCreation(deltaTime);
		HandleKeys();
	}

	m_frameCount++;

	DrawPanel();
}

void EcsSampleApplication::OnLateUpdate(float deltaTime)
{
	m_stageOrder.lateHook = ++m_stageSequence;

	// decided in the first frame which had a physics step
	if (m_checks[check_stages] == CheckResult::Waiting && m_stageOrder.fixedSystem != 0)
		SetCheck(check_stages,
			m_stageOrder.fixedSystem < m_stageOrder.fixedHook &&
			m_stageOrder.fixedHook < m_stageOrder.normalSystem &&
			m_stageOrder.normalSystem < m_stageOrder.updateHook &&
			m_stageOrder.updateHook < m_stageOrder.lateSystem &&
			m_stageOrder.lateSystem < m_stageOrder.lateHook);

	m_stageOrder = {};
	m_stageSequence = 0;
}

void EcsSampleApplication::HandleKeys()
{
	if (window.input.GetKeyDown(KEY_F))
		m_fountainEnabled = !m_fountainEnabled;

	// creating and destroying would change the entity count which the test compares
	if (m_massCreationRunning)
		return;

	if (window.input.GetKeyDown(KEY_L))
		AddLight();
	else if (window.input.GetKeyDown(KEY_K))
		RemoveNewestLight();
	else if (window.input.GetKeyDown(KEY_C))
		AddCamera();
	else if (window.input.GetKeyDown(KEY_V))
		scene.DestroyEntity(scene.GetActiveCamera()); // the scene switches to another one, or creates it
	else if (window.input.GetKeyDown(KEY_X))
		DestroySpawned();
	else if (window.input.GetKeyDown(KEY_M))
		StartMassCreation();
}

void EcsSampleApplication::AddLight()
{
	if (scene.GetPointLightCount() >= SceneLimits::maxPointLights)
		return;

	// only the oldest light is shaded, so the first one has to light the whole scene
	if (scene.GetPointLightCount() == 0)
	{
		EntityFactory::CreatePointLight(graphics, scene, mainLightPosition, mainLightColor);
		return;
	}

	const unsigned int i = m_addedLightCount++;
	const DirectX::XMFLOAT3 position = { -9.0f + 2.0f * float(i % 10), 3.0f, -2.0f };

	const Entity light = EntityFactory::CreatePointLight(graphics, scene, position, { 20.0f, 30.0f, 45.0f });
	scene.GetRegistry().Add<SpawnedComponent>(light);
}

void EcsSampleApplication::RemoveNewestLight()
{
	Entity newest;
	std::uint64_t newestId = 0;

	scene.GetRegistry().ForEach<PointLightComponent, IdComponent>([&](Entity entity, PointLightComponent&, IdComponent& id)
		{
			if (scene.IsAlive(entity) && (newest.IsNull() || id.id > newestId))
			{
				newest = entity;
				newestId = id.id;
			}
		});

	scene.DestroyEntity(newest);
}

void EcsSampleApplication::AddCamera()
{
	if (scene.GetRegistry().Count<CameraComponent>() >= maxCameraCount)
		return;

	const unsigned int i = m_addedCameraCount++;
	const DirectX::XMFLOAT3 position = { -6.0f + 3.0f * float(i % 5), 3.0f + float(i % 3), -12.0f };

	const Entity camera = EntityFactory::CreateCamera(graphics, scene, position);
	scene.GetRegistry().Add<SpawnedComponent>(camera);
	scene.SetActiveCamera(camera);
}

void EcsSampleApplication::DestroySpawned()
{
	scene.GetRegistry().ForEach<SpawnedComponent>([&](Entity entity)
		{
			scene.DestroyEntity(entity);
		});
}

void EcsSampleApplication::RunImmediateChecks()
{
	// handle of a destroyed entity stays invalid after its slot is used again
	{
		Registry registry;

		const Entity oldEntity = registry.Create();
		registry.Destroy(oldEntity);
		const Entity newEntity = registry.Create();

		constexpr std::uint32_t slotMask = 0xFFFFF;

		SetCheck(check_handle, (oldEntity.GetHandle() & slotMask) == (newEntity.GetHandle() & slotMask) && oldEntity != newEntity && !registry.IsValid(oldEntity) && registry.IsValid(newEntity));
	}

	// components and tags can be added and removed
	{
		Registry registry;

		const Entity entity = registry.Create();
		bool passed = !registry.Has<LifetimeComponent>(entity);

		registry.Add<LifetimeComponent>(entity).remaining = 2.0f;
		registry.Add<SpawnedComponent>(entity);

		unsigned int visited = 0;

		registry.ForEach<LifetimeComponent, SpawnedComponent>([&](Entity, LifetimeComponent&) { visited++; });

		passed = passed && visited == 1 && registry.Has<LifetimeComponent, SpawnedComponent>(entity) && registry.Get<LifetimeComponent>(entity).remaining == 2.0f;

		registry.Remove<LifetimeComponent>(entity);
		registry.Remove<SpawnedComponent>(entity);

		passed = passed && !registry.Has<SpawnedComponent>(entity) && registry.TryGet<LifetimeComponent>(entity) == nullptr;

		SetCheck(check_components, passed);
	}
}

void EcsSampleApplication::BeginDeferredChecks()
{
	Registry& registry = scene.GetRegistry();

	// destroying a parent takes its children along
	{
		m_checkParent = scene.CreateEntity("Check parent");
		m_checkChild = scene.CreateEntity("Check child");
		scene.SetParent(m_checkChild, m_checkParent);

		scene.DestroyEntity(m_checkParent);

		// not alive immediately, but components stay until the scene is updated
		m_childrenMarked = !scene.IsAlive(m_checkParent) && !scene.IsAlive(m_checkChild) && registry.IsValid(m_checkChild);
	}

	// child is placed relative to its parent
	{
		m_checkFollowParent = scene.CreateEntity("Check moved parent");
		m_checkFollowChild = scene.CreateEntity("Check moved child");
		scene.SetParent(m_checkFollowChild, m_checkFollowParent);

		registry.Get<TransformComponent>(m_checkFollowParent).SetPosition({ 1.0f, 2.0f, 3.0f });
		registry.Get<TransformComponent>(m_checkFollowChild).SetPosition({ 0.5f, 0.0f, -1.0f });
	}

	// body is removed from the physics world together with its entity
	{
		m_checkBody = scene.CreateEntity("Check body");
		registry.Get<TransformComponent>(m_checkBody).SetPosition(bodyCheckPosition);

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsSphereShape>(bodyCheckRadius);
		description.motionType = PhysicsMotionType::Static;

		scene.AddPhysicsBody(m_checkBody, *physics, description);

		m_bodyFound = physics->OverlapSphere(bodyCheckPosition, bodyCheckRadius).size() == 1;
	}
}

void EcsSampleApplication::FinishDeferredChecks()
{
	Registry& registry = scene.GetRegistry();

	SetCheck(check_children, m_childrenMarked && !registry.IsValid(m_checkParent) && !registry.IsValid(m_checkChild));

	SetCheck(check_transform, IsNear(registry.Get<TransformComponent>(m_checkFollowChild).GetWorldPosition(), { 1.5f, 2.0f, 2.0f }));
	scene.DestroyEntity(m_checkFollowParent);

	// removed at the end of this frame, the query is repeated in the next one
	scene.DestroyEntity(m_checkBody);
}

void EcsSampleApplication::StartMassCreation()
{
	Registry& registry = scene.GetRegistry();

	// fountain keeps running, so its entities are not counted, including expired ones which wait for removal
	m_entityCountBefore = registry.GetEntityCount() - registry.Count<LifetimeComponent>();

	for (unsigned int i = 0; i < massCreationCount; i++)
	{
		const DirectX::XMFLOAT3 position = { -7.8f + 0.4f * float(i % 40), 6.0f + 0.4f * float(i / 40 % 25), 8.0f };

		const Entity cube = EntityFactory::CreateCube(graphics, scene, "ecsStress", { 0.2f, 0.2f, 0.2f }, position, EntityFactory::noRotation, "Stress cube");
		registry.Add<StressComponent>(cube);
	}

	m_massCreationRunning = true;
	m_massCreationDestroyed = false;
	m_massCreationTime = 0.0f;
	m_checks[check_massCreation] = CheckResult::Waiting;
}

void EcsSampleApplication::UpdateMassCreation(float deltaTime)
{
	if (!m_massCreationRunning)
		return;

	Registry& registry = scene.GetRegistry();

	// destroyed in the previous frame, so they are gone by now
	if (m_massCreationDestroyed)
	{
		SetCheck(check_massCreation, registry.Count<StressComponent>() == 0 && registry.GetEntityCount() - registry.Count<LifetimeComponent>() == m_entityCountBefore);

		m_massCreationRunning = false;
		return;
	}

	m_massCreationTime += deltaTime;

	if (m_massCreationTime < massCreationDuration)
		return;

	registry.ForEach<StressComponent>([&](Entity entity)
		{
			scene.DestroyEntity(entity);
		});

	m_massCreationDestroyed = true;
}

void EcsSampleApplication::SetCheck(CheckType check, bool passed)
{
	m_checks[check] = passed ? CheckResult::Passed : CheckResult::Failed;
}

void EcsSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 470.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(460.0f, 640.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("ECS sample"))
	{
		ImGui::Text("F - fountain on/off      M - create and destroy %u cubes", massCreationCount);
		ImGui::Text("L - add a light          K - remove the newest light");
		ImGui::Text("C - add a camera         V - destroy the active camera");
		ImGui::Text("X - destroy spawned      Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::Text("Only the oldest light is shaded and casts shadows");
		ImGui::Separator();

		static constexpr const char* checkNames[check_count] =
		{
			"Old handle stays invalid after its slot is reused",
			"Components are added and removed",
			"Destroying a parent destroys its children",
			"Child follows its parent",
			"Destroyed body is gone from physics queries",
			"Stages run in order",
			"Entity count returns after mass creation (M)"
		};

		for (size_t i = 0; i < m_checks.size(); i++)
		{
			if (m_checks[i] == CheckResult::Waiting)
				ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "waiting  %s", checkNames[i]);
			else if (m_checks[i] == CheckResult::Passed)
				ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "PASS     %s", checkNames[i]);
			else
				ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "FAIL     %s", checkNames[i]);
		}

		const Registry& registry = scene.GetRegistry();

		ImGui::Separator();
		ImGui::Text("Entities: %zu", registry.GetEntityCount());

		const std::pair<const char*, size_t> componentCounts[] =
		{
			{ "Id", registry.Count<IdComponent>() },
			{ "Name", registry.Count<NameComponent>() },
			{ "Transform", registry.Count<TransformComponent>() },
			{ "Hierarchy", registry.Count<HierarchyComponent>() },
			{ "Mesh", registry.Count<MeshComponent>() },
			{ "Primitive", registry.Count<PrimitiveComponent>() },
			{ "Model", registry.Count<ModelComponent>() },
			{ "Material", registry.Count<MaterialComponent>() },
			{ "Camera", registry.Count<CameraComponent>() },
			{ "FreeCamera", registry.Count<FreeCameraComponent>() },
			{ "PointLight", registry.Count<PointLightComponent>() },
			{ "LightSphere", registry.Count<LightSphereComponent>() },
			{ "Physics", registry.Count<PhysicsComponent>() },
			{ "Spin", registry.Count<SpinComponent>() },
			{ "Bob", registry.Count<BobComponent>() },
			{ "Lifetime", registry.Count<LifetimeComponent>() },
			{ "Spawned", registry.Count<SpawnedComponent>() }
		};

		for (const auto& [name, count] : componentCounts)
			ImGui::Text("  %-12s %zu", name, count);

		ImGui::Separator();

		static constexpr const char* stageNames[] = { "Fixed", "Normal", "Late" };

		for (size_t stage = 0; stage < static_cast<size_t>(UpdateStage::Count); stage++)
			for (const SystemScheduler::System& system : scene.GetSystemScheduler().GetSystems(static_cast<UpdateStage>(stage)))
				ImGui::Text("%-7s %s", stageNames[stage], system.name.c_str());
	}

	ImGui::End();
}
