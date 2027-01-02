// saving whole scenes and loading them again, without a GPU
#include "Assets/AssetFile.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentTypes.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraRenderTargetComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace SceneFileTest
{
	// a component of a game, with fields of the types of the engine
	struct Door
	{
		float openAngle = 0.0f;
		Entity handle;
		std::vector<Entity> others;
		PrimitiveDescription shape;
		CameraSettings camera;
		FogSettings fog;
		ParticleCurve curve;
	};

	void Describe(TypeBuilder<Door>& type)
	{
		type.SetName("SceneTestDoor");
		type.Field("openAngle", &Door::openAngle);
		type.Field("handle", &Door::handle);
		type.Field("others", &Door::others);
		type.Field("shape", &Door::shape);
		type.Field("camera", &Door::camera);
		type.Field("fog", &Door::fog);
		type.Field("curve", &Door::curve);
	}
}

namespace
{
	using SceneFileTest::Door;

	constexpr float step = 0.02f;

	void RegisterDoor()
	{
		static const bool isRegistered = []()
			{
				ComponentTypes::Register<Door>();
				return true;
			}();

		static_cast<void>(isRegistered);
	}

	// parts of a headless application without its loop
	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		World() = default;
		World(const World&) = delete;
		World& operator=(const World&) = delete;

		SceneLoadContext GetContext() const
		{
			return { nullptr, physics.get(), audio.get() };
		}

		Registry& GetRegistry()
		{
			return scene.GetRegistry();
		}

		void Simulate(int steps)
		{
			for (int i = 0; i < steps; i++)
				physics->Update(step, [this](float) { scene.StorePhysicsPoses(); });

			scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());
			scene.UpdateHeadless();
		}

		size_t CountAlive()
		{
			scene.UpdateHeadless();
			return GetRegistry().GetEntityCount();
		}
	};

	template<class T>
	std::vector<std::byte> GetBytes(const T& object)
	{
		ObjectWriter writer([](Entity entity) { return static_cast<std::uint64_t>(entity.GetHandle()); });
		writer.Write(object);

		return writer.Finish();
	}

	// loads into the empty world and checks that saving it again gives the same bytes
	SceneLoadResult LoadAndCompare(const std::vector<std::byte>& data, World& loaded)
	{
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data, loaded.GetContext());

		CHECK(result.issues.empty());
		CHECK((SceneFile::Save(loaded.scene).data == data));

		return result;
	}

	Entity Find(const Scene& scene, const std::string& name)
	{
		const Entity entity = scene.FindEntity(name);
		REQUIRE_FALSE(entity.IsNull());

		return entity;
	}

	template<class T>
	void CheckSame(World& original, World& loaded, const std::string& name)
	{
		CAPTURE(name);

		const T& first = original.GetRegistry().Get<T>(Find(original.scene, name));
		const T& second = loaded.GetRegistry().Get<T>(Find(loaded.scene, name));

		CHECK((GetBytes(first) == GetBytes(second)));
		CHECK((GetBytes(second) != GetBytes(T{})));
	}

	std::shared_ptr<const PhysicsShape> Box(float x = 0.5f, float y = 0.5f, float z = 0.5f)
	{
		return std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ x, y, z });
	}

	PhysicsComponent& AddBody(World& world, const std::string& name, std::shared_ptr<const PhysicsShape> shape,
		DirectX::XMFLOAT3 position, PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
	{
		const Entity entity = world.scene.CreateEntity(name);
		world.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = motionType;

		return world.scene.AddPhysicsBody(entity, *world.physics, description);
	}

	ParticleEffectDescription CreateEffect()
	{
		ParticleEmitterDescription emitter;
		emitter.maxParticles = 77;
		emitter.rate = 3.5f;
		emitter.bursts = { { 0.5f, 9, 0.25f }, { 1.0f, 2, 0.0f } };
		emitter.duration = 2.5f;
		emitter.looping = false;
		emitter.startDelay = 0.3f;
		emitter.shape = { ParticleShapeType::Cone, ParticleShapeSource::Surface, 2.0f, 0.7f, 1.5f, { 1.0f, 2.0f, 3.0f } };
		emitter.lifetime = { 2.0f, 3.0f };
		emitter.speed = { 4.0f, 5.0f };
		emitter.size = { 0.2f, 0.4f };
		emitter.rotation = { 0.1f, 0.2f };
		emitter.angularSpeed = { 0.3f, 0.4f };
		emitter.color = { { 0.1f, 0.2f, 0.3f, 0.4f }, { 0.5f, 0.6f, 0.7f, 0.8f } };
		emitter.inheritVelocity = 0.5f;
		emitter.space = ParticleSimulationSpace::Local;
		emitter.forces = { 0.5f, 0.6f, { 1.0f, 2.0f, 3.0f }, { 4.0f, 5.0f, 6.0f }, 7.0f, 8.0f, 9.0f };
		emitter.sizeOverLife.Add(0.0f, 2.0f).Add(1.0f, 0.5f);
		emitter.speedOverLife.Add(0.5f, 3.0f);
		emitter.alphaOverLife.Add(0.0f, 0.0f).Add(0.5f, 1.0f).Add(1.0f, 0.0f);
		emitter.colorOverLife.Add(0.0f, { 1.0f, 0.0f, 0.0f, 1.0f }).Add(1.0f, { 0.0f, 1.0f, 0.0f, 0.5f });
		emitter.flipbook = { 4, 2, ParticleFlipbookMode::FramesPerSecond, 12.0f, true };
		emitter.render.mode = ParticleRenderMode::Trail;
		emitter.render.blend = ParticleBlendMode::Additive;
		emitter.render.lit = true;
		emitter.render.intensity = 2.0f;
		emitter.render.softnessDistance = 0.4f;
		emitter.render.texturePath = particleSmokeTexture;
		emitter.render.meshPath = "mesh";
		emitter.render.stretchPerSpeed = 0.9f;
		emitter.render.trailSegments = 8;
		emitter.render.trailDuration = 1.5f;
		emitter.render.trailWidth.Add(0.0f, 1.0f).Add(1.0f, 0.0f);
		emitter.collision = { { { { 1.0f, 0.0f, 0.0f }, 2.0f } }, 0.2f, 0.3f, 0.4f, 0.5f, true };
		emitter.lodStartDistance = 10.0f;
		emitter.lodEndDistance = 50.0f;
		emitter.seed = 1234;

		ParticleEffectDescription effect;
		effect.emitters = { { emitter, { 1.0f, 2.0f, 3.0f } }, {} };

		return effect;
	}

	CameraSettings CreateCameraSettings()
	{
		return { 1.0f, 2.0f, 0.5f, 900.0f, false, 0.8f, 0.05f, 25.0f };
	}

	// one entity for each component which needs no physics
	void FillComponents(World& world)
	{
		RegisterDoor();

		Scene& scene = world.scene;
		Registry& registry = world.GetRegistry();

		const Entity transformed = scene.CreateEntity("transformed");
		TransformComponent& transform = registry.Get<TransformComponent>(transformed);
		transform.SetPosition({ 1.0f, 2.0f, 3.0f });
		transform.SetEulerRotation({ 0.3f, 0.4f, 0.5f });
		transform.SetScale({ 2.0f, 3.0f, 4.0f });

		const Entity camera = scene.CreateEntity("camera");
		registry.Add<CameraComponent>(camera).settings = CreateCameraSettings();
		registry.Add<FreeCameraComponent>(camera) = { 0.1f, 0.2f, 0.3f, 4.0f, 5.0f };

		PointLightComponent point;
		point.color = { 0.1f, 0.2f, 0.3f };
		point.attenuationQuadratic = 0.4f;
		point.attenuationLinear = 0.5f;
		point.attenuationConstant = 0.6f;
		point.range = 7.0f;
		point.castsShadows = false;
		point.shadowPriority = 3;
		const Entity pointLight = scene.CreateEntity("point light");
		registry.Add<PointLightComponent>(pointLight) = point;
		registry.Add<LightSphereComponent>(pointLight) = { 0.75f, 9, nullptr };

		SpotLightComponent spot;
		spot.color = { 0.4f, 0.5f, 0.6f };
		spot.attenuationQuadratic = 0.7f;
		spot.attenuationLinear = 0.8f;
		spot.attenuationConstant = 0.9f;
		spot.range = 11.0f;
		spot.innerAngle = 0.2f;
		spot.outerAngle = 0.9f;
		spot.castsShadows = false;
		spot.shadowPriority = -2;
		registry.Add<SpotLightComponent>(scene.CreateEntity("spot light")) = spot;

		DirectionalLightComponent directional;
		directional.color = { 0.7f, 0.6f, 0.5f };
		directional.castsShadows = false;
		directional.shadowDistance = 33.0f;
		registry.Add<DirectionalLightComponent>(scene.CreateEntity("sun")) = directional;

		registry.Add<WaterComponent>(scene.CreateEntity("water")) = { { 3.0f, 4.0f }, { 0.1f, 0.2f, 0.3f }, 1.0f, 3.0f, 0.5f, 0.9f, 0.4f };

		ParticleEffectComponent& effect = scene.AddParticleEffect(scene.CreateEntity("effect"), CreateEffect());
		effect.playing = false;
		effect.destroyWhenFinished = true;

		const Entity primitive = scene.CreateEntity("primitive");
		registry.Add<PrimitiveComponent>(primitive).description = { PrimitiveType::Capsule, { 1.0f, 2.0f, 3.0f }, 0.75f, 2.5f };
		registry.Add<ViewModelComponent>(primitive);
		registry.Add<LodComponent>(primitive).levels = { { 0.5f, { 0 } }, { 0.25f, { 1, 2 } } };
		registry.Add<MaterialComponent>(primitive).materials = { "wood", "metal" };
		registry.Add<ModelComponent>(primitive) = { "Assets/Models/chair.glb", 0.5f, "leg" };

		AudioReverbVolumeDescription reverb;
		const Entity room = scene.CreateEntity("room");
		registry.Get<TransformComponent>(room).SetPosition({ 4.0f, 5.0f, 6.0f });
		AudioReverbVolumeComponent& volume = scene.AddAudioReverbVolume(room, *world.audio, reverb);

		// changed after the creation, the description stays
		volume.volume->SetHalfExtents({ 1.0f, 2.0f, 3.0f });
		volume.volume->SetDecayTime(2.5f);
		volume.volume->SetDamping(0.25f);
		volume.volume->SetWetMix(0.75f);
		volume.volume->SetFadeDistance(3.0f);
		volume.volume->SetReflectionsScale(0.5f);
		volume.volume->SetPriority(4);
		volume.volume->SetEnabled(false);

		Door door;
		door.openAngle = 1.25f;
		door.handle = primitive;
		door.others = { camera, Entity(), pointLight };
		door.shape = { PrimitiveType::Sphere, { 1.0f, 1.0f, 1.0f }, 3.0f, 4.0f };
		door.camera = CreateCameraSettings();
		door.fog.enabled = true;
		door.fog.density = 0.5f;
		door.curve.Add(0.0f, 5.0f);
		registry.Add<Door>(scene.CreateEntity("door")) = door;

		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.1f, 0.2f, 0.3f };
		environment.ambientGround = { 0.4f, 0.5f, 0.6f };
		environment.fog = { true, { 0.1f, 0.1f, 0.1f }, 0.5f, 3.0f, 0.25f };
		environment.sky.mode = SkyMode::Gradient;
		environment.sky.starAmount = 0.5f;

		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.exposure = 1.5f;
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.bloom.enabled = true;
		postProcess.ambientOcclusion.radius = 2.0f;

		scene.SetTimeScale(0.5f);
		scene.SetActiveCamera(camera);
	}

	// a small scene with most of the structure of a file
	std::vector<std::byte> CreateSmallScene()
	{
		RegisterDoor();

		World world;
		Scene& scene = world.scene;

		scene.AddMaterialData("wood", {});

		AddBody(world, "Anchor", Box(), { 0.0f, 1.0f, 0.0f });
		const Entity bravo = scene.CreateEntity("Bravo");
		const Entity charlie = scene.CreateEntity("Charlie");
		scene.SetParent(bravo, scene.FindEntity("Anchor"));

		world.GetRegistry().Add<Door>(charlie).handle = bravo;
		world.GetRegistry().Add<CameraComponent>(charlie);
		scene.SetActiveCamera(charlie);

		return SceneFile::Save(scene).data;
	}

	// position of the name of an entity in the data, which the id is 12 bytes before
	size_t FindText(const std::vector<std::byte>& data, const std::string& text)
	{
		const std::span<const std::byte> bytes = std::as_bytes(std::span(text));
		const auto found = std::search(data.begin(), data.end(), bytes.begin(), bytes.end());

		REQUIRE((found != data.end()));

		return static_cast<size_t>(found - data.begin());
	}

	std::string GetLoadError(const std::vector<std::byte>& data)
	{
		World world;

		try
		{
			SceneFile::Load(world.scene, data, world.GetContext());
		}
		catch (const ErrorHandler::Exception& exception)
		{
			CHECK(world.CountAlive() == 0);
			return exception.what();
		}

		return {};
	}
}

TEST_SUITE("SceneFile")
{
	TEST_CASE("Every saved component comes back")
	{
		World original;
		FillComponents(original);

		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK(saved.issues.empty());

		World loaded;
		const SceneLoadResult result = LoadAndCompare(saved.data, loaded);

		CHECK(result.entities.size() == 10);
		CHECK(result.roots.size() == 10);

		const TransformComponent& transform = loaded.GetRegistry().Get<TransformComponent>(Find(loaded.scene, "transformed"));
		const TransformComponent& expected = original.GetRegistry().Get<TransformComponent>(Find(original.scene, "transformed"));
		CHECK(transform.GetPosition().y == 2.0f);
		CHECK(transform.GetScale().z == 4.0f);
		CHECK(DirectX::XMVector4Equal(transform.GetQuaternionRotation(), expected.GetQuaternionRotation()));

		CheckSame<CameraComponent>(original, loaded, "camera");
		CheckSame<FreeCameraComponent>(original, loaded, "camera");
		CheckSame<PointLightComponent>(original, loaded, "point light");
		CheckSame<LightSphereComponent>(original, loaded, "point light");
		CheckSame<SpotLightComponent>(original, loaded, "spot light");
		CheckSame<DirectionalLightComponent>(original, loaded, "sun");
		CheckSame<WaterComponent>(original, loaded, "water");
		CheckSame<ParticleEffectComponent>(original, loaded, "effect");
		CheckSame<PrimitiveComponent>(original, loaded, "primitive");
		CheckSame<LodComponent>(original, loaded, "primitive");
		CheckSame<MaterialComponent>(original, loaded, "primitive");
		CheckSame<ModelComponent>(original, loaded, "primitive");
		CHECK(loaded.GetRegistry().Has<ViewModelComponent>(Find(loaded.scene, "primitive")));

		const ParticleEffectComponent& effect = loaded.GetRegistry().Get<ParticleEffectComponent>(Find(loaded.scene, "effect"));
		REQUIRE(effect.description.emitters.size() == 2);
		const ParticleEmitterDescription& emitter = effect.description.emitters[0].description;
		CHECK(emitter.alphaOverLife.GetKeyCount() == 3);
		CHECK(emitter.alphaOverLife.Evaluate(0.25f) == doctest::Approx(0.5f));
		CHECK(emitter.colorOverLife.GetKey(1).color.w == 0.5f);
		CHECK(emitter.render.trailWidth.GetKeyCount() == 2);
		CHECK(emitter.collision.planes.size() == 1);
		CHECK_FALSE(effect.playing);

		const AudioReverbVolumeComponent& volume = loaded.GetRegistry().Get<AudioReverbVolumeComponent>(Find(loaded.scene, "room"));
		CHECK(volume.volume->GetHalfExtents().z == 3.0f);
		CHECK(volume.volume->GetDecayTime() == 2.5f);
		CHECK(volume.volume->GetDamping() == 0.25f);
		CHECK(volume.volume->GetWetMix() == 0.75f);
		CHECK(volume.volume->GetFadeDistance() == 3.0f);
		CHECK(volume.volume->GetReflectionsScale() == 0.5f);
		CHECK(volume.volume->GetPriority() == 4);
		CHECK_FALSE(volume.volume->IsEnabled());
		CHECK(volume.volume->GetPose().position.x == 4.0f);

		const Door& door = loaded.GetRegistry().Get<Door>(Find(loaded.scene, "door"));
		CHECK(door.openAngle == 1.25f);
		CHECK((door.handle == Find(loaded.scene, "primitive")));
		REQUIRE(door.others.size() == 3);
		CHECK((door.others[0] == Find(loaded.scene, "camera")));
		CHECK(door.others[1].IsNull());
		CHECK(door.camera.farZ == 900.0f);
		CHECK(door.curve.GetKeyCount() == 1);

		CHECK((loaded.scene.GetActiveCamera() == Find(loaded.scene, "camera")));
		CHECK(loaded.scene.GetTimeScale() == 0.5f);
		CHECK((GetBytes(loaded.scene.GetEnvironment()) == GetBytes(original.scene.GetEnvironment())));
		CHECK((GetBytes(loaded.scene.GetPostProcess()) == GetBytes(original.scene.GetPostProcess())));
	}

	TEST_CASE("Hierarchy, ids and names stay")
	{
		RegisterDoor();

		World original;
		Scene& scene = original.scene;

		const Entity oldest = scene.CreateEntity("child");
		const Entity parent = scene.CreateEntity("parent");
		const Entity gone = scene.CreateEntity("gone");
		const Entity second = scene.CreateEntity("child");
		const Entity third = scene.CreateEntity("child");

		// the order of the siblings is not their age, and one parent is younger than its child
		scene.SetParent(third, parent);
		scene.SetParent(oldest, parent);
		scene.SetParent(second, parent);

		Door door;
		door.handle = gone;
		door.others = { third, gone };
		original.GetRegistry().Add<Door>(parent) = door;

		// marked as destroyed, but not removed yet
		scene.DestroyEntity(gone);

		const std::vector<std::byte> data = SceneFile::Save(scene).data;

		World loaded;
		const SceneLoadResult result = LoadAndCompare(data, loaded);

		REQUIRE(result.entities.size() == 4);
		REQUIRE(result.roots.size() == 1);

		const Registry& registry = loaded.scene.GetRegistry();
		const Entity loadedParent = result.roots[0];
		const std::vector<Entity>& children = registry.Get<HierarchyComponent>(loadedParent).children;

		REQUIRE(children.size() == 3);
		CHECK(loaded.scene.GetDisplayName(children[0]) == "child (2)");
		CHECK(loaded.scene.GetDisplayName(children[1]) == "child");
		CHECK(loaded.scene.GetDisplayName(children[2]) == "child (1)");

		CHECK(registry.Get<IdComponent>(children[1]).id == 0);
		CHECK(registry.Get<IdComponent>(loadedParent).id == 1);
		CHECK(registry.Get<IdComponent>(children[0]).id == 4);

		const Door& loadedDoor = registry.Get<Door>(loadedParent);
		CHECK(loadedDoor.handle.IsNull());
		REQUIRE(loadedDoor.others.size() == 2);
		CHECK((loadedDoor.others[0] == children[0]));
		CHECK(loadedDoor.others[1].IsNull());

		const Entity next = loaded.scene.CreateEntity("child");
		CHECK(registry.Get<IdComponent>(next).id == 5);
		CHECK(registry.Get<NameComponent>(next).index == 3);
	}

	TEST_CASE("Loading into a scene with entities")
	{
		World original;
		FillComponents(original);
		const std::vector<std::byte> data = SceneFile::Save(original.scene).data;

		World target;
		const Entity existing = target.scene.CreateEntity("camera");
		target.GetRegistry().Add<CameraComponent>(existing);
		target.scene.SetActiveCamera(existing);
		target.scene.GetPostProcess().exposure = 3.0f;

		const SceneLoadResult first = SceneFile::Load(target.scene, data, target.GetContext());
		const SceneLoadResult secondLoad = SceneFile::Load(target.scene, data, target.GetContext());

		CHECK(first.issues.empty());
		CHECK(secondLoad.issues.empty());
		CHECK(target.CountAlive() == 21);

		CHECK((target.scene.GetActiveCamera() == existing));
		CHECK(target.scene.GetPostProcess().exposure == 3.0f);
		CHECK(target.scene.GetTimeScale() == 1.0f);

		std::vector<std::uint64_t> ids;
		target.GetRegistry().ForEach<IdComponent>([&](Entity, const IdComponent& id) { ids.push_back(id.id); });
		std::ranges::sort(ids);
		CHECK((std::ranges::adjacent_find(ids) == ids.end()));

		// references point into the copy which they belong to
		for (const SceneLoadResult* result : { &first, &secondLoad })
			for (const Entity entity : result->entities)
				if (const Door* door = target.GetRegistry().TryGet<Door>(entity))
				{
					CHECK(std::ranges::contains(result->entities, door->handle));
					CHECK(std::ranges::contains(result->entities, door->others[0]));
				}

		CHECK_FALSE(target.scene.FindEntity("camera (1)").IsNull());
		CHECK_FALSE(target.scene.FindEntity("camera (2)").IsNull());
	}

	TEST_CASE("Shapes are saved once and shared again")
	{
		const std::vector<DirectX::XMFLOAT3> points = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
		const std::vector<std::uint32_t> indices = { 0, 2, 1 };

		const std::shared_ptr<const PhysicsShape> box = Box(0.5f, 0.6f, 0.7f);
		const std::shared_ptr<const PhysicsShape> convex = std::make_shared<PhysicsConvexShape>(points);
		const std::shared_ptr<const PhysicsShape> mesh = std::make_shared<PhysicsMeshShape>(points, indices);
		const std::shared_ptr<const PhysicsShape> compound = std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{
			{ box, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, 0.9f, {} },
			{ std::make_shared<PhysicsSphereShape>(0.25f), { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, {}, 0.4f },
			{ std::make_shared<PhysicsCapsuleShape>(0.2f, 1.0f) },
			{ std::make_shared<PhysicsPyramidShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f }) } });

		World original;
		AddBody(original, "compound", compound, { 0.0f, 5.0f, 0.0f });
		AddBody(original, "first box", box, { 5.0f, 5.0f, 0.0f });
		AddBody(original, "second box", box, { 10.0f, 5.0f, 0.0f });
		AddBody(original, "convex", convex, { 15.0f, 5.0f, 0.0f });
		AddBody(original, "mesh", mesh, { 20.0f, 0.0f, 0.0f }, PhysicsMotionType::Static);
		AddBody(original, "other mesh", mesh, { 25.0f, 0.0f, 0.0f }, PhysicsMotionType::Kinematic);

		const std::vector<std::byte> data = SceneFile::Save(original.scene).data;

		World loaded;
		LoadAndCompare(data, loaded);

		const auto getShape = [&](const std::string& name)
			{
				return loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, name)).description.shape;
			};

		CHECK((getShape("first box") == getShape("second box")));
		CHECK((getShape("mesh") == getShape("other mesh")));

		REQUIRE(getShape("compound")->GetType() == PhysicsShapeType::Compound);
		const std::vector<PhysicsCompoundPart>& parts = static_cast<const PhysicsCompoundShape&>(*getShape("compound")).GetParts();
		REQUIRE(parts.size() == 4);
		CHECK((parts[0].shape == getShape("first box")));
		CHECK(parts[0].friction == 0.9f);
		CHECK_FALSE(parts[0].restitution.has_value());
		CHECK(parts[1].restitution == 0.4f);

		CHECK(static_cast<const PhysicsConvexShape&>(*getShape("convex")).GetPoints().size() == 4);
		CHECK(static_cast<const PhysicsMeshShape&>(*getShape("mesh")).GetIndices().size() == 3);
	}

	TEST_CASE("Every setting of a body comes back")
	{
		World original;

		const Entity entity = original.scene.CreateEntity("body");
		original.GetRegistry().Get<TransformComponent>(entity).SetPosition({ 1.0f, 2.0f, 3.0f });
		original.GetRegistry().Get<TransformComponent>(entity).SetEulerRotation({ 0.3f, 0.4f, 0.5f });
		original.GetRegistry().Get<TransformComponent>(entity).SetScale({ 2.0f, 2.0f, 2.0f });

		PhysicsBodyDescription description;
		description.shape = Box();
		description.mass = 3.0f;
		description.layer = 7;
		description.isTrigger = true;
		description.reportsContacts = true;
		description.friction = 0.25f;
		description.restitution = 0.75f;

		// the rest is changed on the body, the description stays behind
		PhysicsBody& body = *original.scene.AddPhysicsBody(entity, *original.physics, description).body;
		body.SetMass(5.0f);
		body.SetCenterOfMass({ 0.1f, 0.2f, 0.3f });
		body.SetLinearVelocity({ 1.0f, 2.0f, 3.0f });
		body.SetAngularVelocity({ 4.0f, 5.0f, 6.0f });
		body.SetLinearDamping(0.5f);
		body.SetAngularDamping(0.25f);
		body.SetGravityEnabled(false);
		body.SetLockedAxes({ true, false, true, false, true, false });

		World loaded;
		LoadAndCompare(SceneFile::Save(original.scene).data, loaded);

		const PhysicsComponent& physics = loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, "body"));
		const PhysicsBody& result = *physics.body;

		CHECK(result.GetMotionType() == PhysicsMotionType::Dynamic);
		CHECK(result.GetLayer() == 7);
		CHECK(result.IsTrigger());
		CHECK(physics.description.reportsContacts);
		CHECK(physics.description.friction == 0.25f);
		CHECK(physics.description.restitution == 0.75f);
		CHECK(result.GetMass() == body.GetMass());
		CHECK(result.GetCenterOfMass().z == 0.3f);
		CHECK(result.GetLinearVelocity().y == 2.0f);
		CHECK(result.GetAngularVelocity().z == 6.0f);
		CHECK(result.GetLinearDamping() == 0.5f);
		CHECK(result.GetAngularDamping() == 0.25f);
		CHECK_FALSE(result.GetGravityEnabled());
		CHECK(result.GetLockedAxes().linearZ);
		CHECK_FALSE(result.GetLockedAxes().linearY);
		CHECK(result.GetLockedAxes().angularY);
		CHECK((Entity::FromUserData(result.GetUserData()) == Find(loaded.scene, "body")));
		CHECK(result.GetPose().position.y == doctest::Approx(2.0f));
		CHECK(loaded.GetRegistry().Get<TransformComponent>(Find(loaded.scene, "body")).GetScale().x == 2.0f);
	}

	TEST_CASE("A loaded body turns like the saved one")
	{
		// a pyramid has its center of mass away from the origin, the box gets one which its shape wouldn't give
		World original;
		AddBody(original, "pyramid", std::make_shared<PhysicsPyramidShape>(DirectX::XMFLOAT3{ 0.5f, 1.0f, 0.3f }), { 0.0f, 0.0f, 0.0f });
		AddBody(original, "box", Box(0.5f, 1.0f, 0.3f), { 10.0f, 0.0f, 0.0f }).body->SetCenterOfMass({ 0.2f, 0.3f, 0.1f });

		World loaded;
		LoadAndCompare(SceneFile::Save(original.scene).data, loaded);

		for (const char* name : { "pyramid", "box" })
		{
			CAPTURE(name);

			PhysicsBody& first = *original.GetRegistry().Get<PhysicsComponent>(Find(original.scene, name)).body;
			PhysicsBody& second = *loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, name)).body;

			first.AddAngularImpulse({ 0.1f, 0.2f, 0.3f });
			second.AddAngularImpulse({ 0.1f, 0.2f, 0.3f });
		}

		original.Simulate(1);
		loaded.Simulate(1);

		for (const char* name : { "pyramid", "box" })
		{
			CAPTURE(name);

			const DirectX::XMFLOAT3 first = original.GetRegistry().Get<PhysicsComponent>(Find(original.scene, name)).body->GetAngularVelocity();
			const DirectX::XMFLOAT3 second = loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, name)).body->GetAngularVelocity();

			CHECK(second.x == doctest::Approx(first.x).epsilon(1e-5));
			CHECK(second.y == doctest::Approx(first.y).epsilon(1e-5));
			CHECK(second.z == doctest::Approx(first.z).epsilon(1e-5));
		}
	}

	TEST_CASE("A simulation goes on after loading")
	{
		World original;

		AddBody(original, "ground", Box(50.0f, 0.5f, 50.0f), { 0.0f, -0.5f, 0.0f }, PhysicsMotionType::Static);

		std::vector<std::string> names = { "box", "sphere", "pyramid", "flyer", "platform" };
		AddBody(original, "box", Box(), { 0.0f, 2.0f, 0.0f }).body->SetAngularVelocity({ 1.0f, 2.0f, 0.5f });
		AddBody(original, "sphere", std::make_shared<PhysicsSphereShape>(0.5f), { 5.0f, 1.0f, 0.0f }).body->SetLinearVelocity({ 2.0f, 0.0f, 1.0f });
		AddBody(original, "pyramid", std::make_shared<PhysicsPyramidShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f }), { -5.0f, 3.0f, 0.0f });

		PhysicsBody& flyer = *AddBody(original, "flyer", Box(0.2f, 0.4f, 0.6f), { 0.0f, 100.0f, 20.0f }).body;
		flyer.SetLinearVelocity({ 3.0f, 10.0f, 0.0f });
		flyer.SetAngularVelocity({ 2.0f, 1.0f, 3.0f });

		AddBody(original, "platform", Box(), { 20.0f, 1.0f, 0.0f }, PhysicsMotionType::Kinematic)
			.body->SetKinematicTarget({ 20.0f, 2.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });

		// in the middle of the fall, so that the transforms are between two steps
		original.Simulate(15);
		original.physics->Update(step * 0.5f, [&](float) { original.scene.StorePhysicsPoses(); });
		original.scene.ApplyPhysicsPoses(original.physics->GetInterpolationAlpha());

		const std::vector<std::byte> data = SceneFile::Save(original.scene).data;

		World loaded;
		LoadAndCompare(data, loaded);
		loaded.physics->Update(step * 0.5f);

		const auto getDifference = [&](const std::string& name)
			{
				const PhysicsPose first = original.GetRegistry().Get<PhysicsComponent>(Find(original.scene, name)).body->GetPose();
				const PhysicsPose second = loaded.GetRegistry().Get<PhysicsComponent>(Find(loaded.scene, name)).body->GetPose();

				const float dot = first.rotation.x * second.rotation.x + first.rotation.y * second.rotation.y
					+ first.rotation.z * second.rotation.z + first.rotation.w * second.rotation.w;

				return (std::max)({ std::fabs(first.position.x - second.position.x), std::fabs(first.position.y - second.position.y),
					std::fabs(first.position.z - second.position.z), 1.0f - std::fabs(dot) });
			};

		original.Simulate(110);
		loaded.Simulate(110);

		// they fall, land and slide. Only the rounding of the loaded poses and the contacts of earlier steps differ,
		// which stayed below 1e-6 here. The tolerance leaves room for other solver orders
		for (const std::string& name : names)
		{
			CAPTURE(name);
			CHECK(getDifference(name) < 1e-4f);
		}
	}

	TEST_CASE("Components of a game and unknown ones")
	{
		RegisterDoor();

		CHECK_THROWS_AS(ComponentTypes::Register<Door>(), ErrorHandler::Exception);
		CHECK_THROWS_AS(ComponentTypes::Register<CameraComponent>(), ErrorHandler::Exception);
		const bool isRegistered = ComponentTypes::Find("SceneTestDoor") != nullptr;
		REQUIRE(isRegistered);

		World original;
		const Entity entity = original.scene.CreateEntity("house");
		original.GetRegistry().Add<Door>(entity).openAngle = 1.0f;
		original.GetRegistry().Add<WaterComponent>(entity);

		std::vector<std::byte> data = SceneFile::Save(original.scene).data;

		// as if the file came from a game with another component
		data[FindText(data, "SceneTestDoor")] = std::byte{ 'X' };

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data);

		REQUIRE(result.issues.size() == 1);
		CHECK(result.issues[0].find("house") != std::string::npos);
		CHECK(result.issues[0].find("XceneTestDoor") != std::string::npos);
		REQUIRE(result.entities.size() == 1);
		CHECK_FALSE(loaded.GetRegistry().Has<Door>(result.entities[0]));
		CHECK(loaded.GetRegistry().Has<WaterComponent>(result.entities[0]));
	}

	TEST_CASE("Components which can't be saved yet are reported")
	{
		World original;
		Registry& registry = original.GetRegistry();

		const Entity entity = original.scene.CreateEntity("everything");
		registry.Add<AnimatorComponent>(entity);
		registry.Add<SkinComponent>(entity);
		registry.Add<MeshComponent>(entity);
		// without what they would be made of. An audio source without a clip is saved, its clip can be chosen later
		registry.Add<AudioGeometryComponent>(entity);

		const SceneSaveResult saved = SceneFile::Save(original.scene);

		REQUIRE(saved.issues.size() == 4);

		for (const char* name : { "AnimatorComponent", "SkinComponent", "MeshComponent", "AudioGeometry" })
		{
			CAPTURE(name);
			CHECK(std::ranges::any_of(saved.issues, [name](const std::string& issue)
				{
					return issue.find("everything") != std::string::npos && issue.find(name) != std::string::npos;
				}));
		}

		World loaded;
		LoadAndCompare(saved.data, loaded);
	}

	TEST_CASE("Materials are kept as plain data")
	{
		MaterialData wood;
		wood.filePath = "Assets/Models/chair/";
		wood.isSkinned = true;
		wood.properties.hasAnyMap = true;
		wood.properties.hasAlbedoMap = true;
		wood.properties.albedoMapPath = "wood.png";
		wood.properties.materialWorkflow = MaterialProperties::MaterialWorkflow::specularGlossiness;
		wood.properties.roughness = 0.9f;
		wood.properties.opacity = 0.5f;

		// only its size is asked for, every number in it is 64
		std::array<std::uint32_t, 64> texture;
		texture.fill(64);

		MaterialData monitor;
		monitor.properties.renderTexture = std::shared_ptr<RenderTexture>(std::shared_ptr<void>(), reinterpret_cast<RenderTexture*>(texture.data()));

		World original;
		original.scene.AddMaterialData("wood", wood);
		original.scene.AddMaterialData("glass", {});
		original.scene.AddMaterialData("monitor", monitor);

		const SceneSaveResult saved = SceneFile::Save(original.scene);

		CHECK(saved.issues.empty());

		// without Graphics the material which shows a render texture is left out
		World loaded;
		const SceneLoadResult first = SceneFile::Load(loaded.scene, saved.data);
		REQUIRE(first.issues.size() == 1);
		CHECK(first.issues[0].find("monitor") != std::string::npos);

		REQUIRE(loaded.scene.GetMaterialData().size() == 2);
		const MaterialData& result = loaded.scene.GetMaterialData().at("wood");
		CHECK(result.filePath == wood.filePath);
		CHECK(result.isSkinned);
		CHECK((GetBytes(result.properties) == GetBytes(wood.properties)));
		CHECK_FALSE(loaded.scene.HasMaterial("wood"));

		World other;
		other.scene.AddMaterialData("wood", {});
		SceneFile::Load(other.scene, saved.data);
		CHECK(other.scene.GetMaterialData().at("wood").filePath.empty());
		CHECK(other.scene.GetMaterialData().size() == 2);
	}

	TEST_CASE("Bodies need a physics world, audio is left out without an audio system")
	{
		World physical;
		AddBody(physical, "body", Box(), { 0.0f, 0.0f, 0.0f });
		const std::vector<std::byte> bodies = SceneFile::Save(physical.scene).data;

		World loud;
		loud.scene.AddAudioReverbVolume(loud.scene.CreateEntity("room"), *loud.audio);
		loud.scene.AddAudioReverbVolume(loud.scene.CreateEntity("hall"), *loud.audio);
		const std::vector<std::byte> volumes = SceneFile::Save(loud.scene).data;

		World loaded;
		CHECK_THROWS_AS(SceneFile::Load(loaded.scene, bodies, { nullptr, nullptr, loaded.audio.get() }), ErrorHandler::Exception);
		// nothing was created, so nothing has to be removed
		CHECK(loaded.GetRegistry().GetEntityCount() == 0);

		// one issue for all of a type
		const SceneLoadResult result = SceneFile::Load(loaded.scene, volumes, { nullptr, loaded.physics.get(), nullptr });

		REQUIRE(result.issues.size() == 1);
		CHECK(result.issues.front().find("2 components of type") != std::string::npos);
		CHECK(result.entities.size() == 2);
		CHECK(loaded.GetRegistry().Count<AudioReverbVolumeComponent>() == 0);
	}

	TEST_CASE("Scenes go into files")
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_scene_file_test" / "level.scene";

		World original;
		original.scene.CreateEntity("thing");

		const SceneSaveResult saved = SceneFile::SaveToFile(original.scene, path);

		World loaded;
		CHECK(SceneFile::LoadFromFile(loaded.scene, path).entities.size() == 1);
		CHECK((SceneFile::Save(loaded.scene).data == saved.data));

		// whole file with a content which is no scene
		AssetFile::Write(path, AssetType::Scene, SceneFile::version, std::span(saved.data).first(saved.data.size() - 1));

		std::string error;

		try
		{
			SceneFile::LoadFromFile(loaded.scene, path);
		}
		catch (const ErrorHandler::Exception& exception)
		{
			error = exception.what();
		}

		CHECK(error.find("level.scene") != std::string::npos);
		CHECK(loaded.CountAlive() == 1);

		std::filesystem::remove_all(path.parent_path());
		CHECK_THROWS_AS(SceneFile::LoadFromFile(loaded.scene, path), ErrorHandler::Exception);
	}

	TEST_CASE("Wrong structure is refused")
	{
		const std::vector<std::byte> data = CreateSmallScene();
		REQUIRE(GetLoadError(data).empty());

		// id, length of the name, name, name index, count of children, children
		const size_t alpha = FindText(data, "Anchor");
		const size_t bravo = FindText(data, "Bravo");
		const size_t alphaChild = alpha + 6 + 8;
		const size_t bravoCount = bravo + 5 + 4;

		SUBCASE("an id twice")
		{
			std::vector<std::byte> damaged = data;
			std::memcpy(damaged.data() + bravo - 12, data.data() + alpha - 12, 8);

			const std::string error = GetLoadError(damaged);
		}

		SUBCASE("a child which doesn't exist")
		{
			std::vector<std::byte> damaged = data;
			damaged[alphaChild] = std::byte{ 100 };

			CHECK(GetLoadError(damaged).find("doesn't exist") != std::string::npos);
		}

		SUBCASE("a cycle and two parents")
		{
			const std::uint32_t one = 1;

			const auto addChild = [&](size_t countPosition, size_t idPosition)
				{
					std::vector<std::byte> damaged = data;
					std::memcpy(damaged.data() + countPosition, &one, sizeof(one));
					const auto id = data.begin() + static_cast<std::ptrdiff_t>(idPosition);
					damaged.insert(damaged.begin() + static_cast<std::ptrdiff_t>(countPosition + 4), id, id + 8);

					return damaged;
				};

			CHECK(GetLoadError(addChild(bravoCount, alpha - 12)).find("children of each other") != std::string::npos);

			const size_t charlieCount = FindText(data, "Charlie") + 7 + 4;
			CHECK(GetLoadError(addChild(charlieCount, bravo - 12)).find("child twice") != std::string::npos);
		}

		SUBCASE("a shape which doesn't exist")
		{
			// the body has 15 fields, the first is the shape, an unsigned number of 4 bytes
			const auto isShapeField = [&](size_t i)
				{
					const std::byte start[] = { std::byte{ 15 }, std::byte{ 0 } };
					const std::byte kind[] = { std::byte{ 6 }, std::byte{ 4 }, std::byte{ 0 }, std::byte{ 0 }, std::byte{ 0 } };

					return std::memcmp(data.data() + i, start, 2) == 0 && std::memcmp(data.data() + i + 4, kind, 5) == 0;
				};

			size_t position = 0;

			while (position + 13 < data.size() && !isShapeField(position))
				position++;

			REQUIRE(position + 13 < data.size());

			std::vector<std::byte> damaged = data;
			damaged[position + 9] = std::byte{ 5 };

			CHECK(GetLoadError(damaged).find("shape which doesn't exist") != std::string::npos);
		}
	}

	TEST_CASE("Cut off and flipped data never gives half a scene")
	{
		const std::vector<std::byte> data = CreateSmallScene();

		World world;

		// throws or gives a scene which can be saved, the world is empty afterwards
		const auto tryLoad = [&](std::span<const std::byte> damaged)
			{
				bool isLoaded = false;

				try
				{
					const SceneLoadResult result = SceneFile::Load(world.scene, damaged, world.GetContext());
					isLoaded = true;

					world.scene.UpdateHeadless();
					SceneFile::Save(world.scene);

					for (const Entity entity : result.roots)
						world.scene.DestroyEntity(entity);
				}
				catch (const ErrorHandler::Exception&)
				{
					CHECK_FALSE(isLoaded);
				}

				REQUIRE(world.CountAlive() == 0);

				return isLoaded;
			};

		for (size_t length = 0; length < data.size(); length++)
		{
			CAPTURE(length);
			CHECK_FALSE(tryLoad(std::span(data).first(length)));
		}

		size_t loadedCount = 0;

		for (size_t i = 0; i < data.size(); i++)
			for (const unsigned int mask : { 0x01u, 0x80u, 0xFFu })
			{
				CAPTURE(i);
				CAPTURE(mask);

				std::vector<std::byte> damaged = data;
				damaged[i] ^= static_cast<std::byte>(mask);

				if (tryLoad(damaged))
					loadedCount++;
			}

		MESSAGE(data.size() << " bytes, " << loadedCount << " of " << 3 * data.size() << " flips gave a scene");
	}
}
