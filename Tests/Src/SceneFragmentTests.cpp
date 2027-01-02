// some entities of a scene as bytes: destroyed and restored with their ids, and duplicated. Without a GPU
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentTypes.h"
#include "Scene/EntityFactory.h"
#include "Scene/MeshGeometry.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneFragment.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DataComponents.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/FoliageComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainEditing.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>

namespace SceneFragmentTest
{
	struct Inner
	{
		Entity entity;
	};

	// a component of a game which refers to entities in every way which a description has
	struct Link
	{
		Entity target;
		std::vector<Entity> others;
		std::optional<Entity> maybe;
		std::vector<Inner> nested;
	};

	void Describe(TypeBuilder<Inner>& type)
	{
		type.SetName("FragmentTestInner");
		type.Field("entity", &Inner::entity);
	}

	void Describe(TypeBuilder<Link>& type)
	{
		type.SetName("FragmentTestLink");
		type.Field("target", &Link::target);
		type.Field("others", &Link::others);
		type.Field("maybe", &Link::maybe);
		type.Field("nested", &Link::nested);
	}
}

namespace
{
	using SceneFragmentTest::Link;

	constexpr float step = 0.02f;
	const std::string fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		World()
		{
			static const bool isRegistered = (ComponentTypes::Register<Link>(), true);
			static_cast<void>(isRegistered);
		}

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

		Entity Find(const std::string& name)
		{
			const Entity entity = scene.FindEntity(name);
			REQUIRE_FALSE(entity.IsNull());

			return entity;
		}

		std::vector<std::byte> Save()
		{
			return SceneFile::Save(scene).data;
		}

		void Destroy(std::span<const Entity> entities)
		{
			for (const Entity entity : entities)
				scene.DestroyEntity(entity);
		}

		SceneFragment Capture(std::initializer_list<const char*> names)
		{
			std::vector<Entity> entities;

			for (const char* name : names)
				entities.push_back(Find(name));

			return SceneFragment::Capture(scene, entities);
		}

		SceneLoadResult Restore(const SceneFragment& fragment)
		{
			const SceneLoadResult result = fragment.Restore(scene, GetContext());

			for (const std::string& issue : result.issues)
				MESSAGE(issue);

			CHECK(result.issues.empty());

			return result;
		}
	};

	std::shared_ptr<const PhysicsShape> Box()
	{
		return std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });
	}

	Entity AddBody(World& world, const std::string& name, std::shared_ptr<const PhysicsShape> shape, DirectX::XMFLOAT3 position,
		PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
	{
		const Entity entity = world.scene.CreateEntity(name);
		world.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = motionType;

		world.scene.AddPhysicsBody(entity, *world.physics, description);

		return entity;
	}

	std::shared_ptr<const TerrainTileData> MakeTile()
	{
		return std::make_shared<const TerrainTileData>(TerrainTileData::Create(16.0f, 17, -10.0f, 40.0f, { TerrainLayer{ "Grass" } }, 16));
	}

	Entity AddGround(World& world, const std::string& name, float x)
	{
		const std::shared_ptr<const TerrainTileData> tile = MakeTile();
		const Entity entity = AddBody(world, name, TerrainAssets::GetSharedShape(tile), { x, -20.0f, 0.0f }, PhysicsMotionType::Static);

		world.scene.AddTerrain(entity, tile);

		return entity;
	}

	MeshGeometryDescription MakeTriangle()
	{
		MeshGeometryDescription description;
		description.vertices =
		{
			{ .position = { -1.0f, 0.0f, 1.0f } },
			{ .position = { 1.0f, 0.0f, 1.0f } },
			{ .position = { 1.0f, 0.0f, -1.0f } }
		};
		description.indices = { 0, 1, 2 };

		return description;
	}

	// a scene with hierarchy, bodies, cameras, lights, materials, tables and references
	void Fill(World& world)
	{
		Scene& scene = world.scene;
		Registry& registry = world.GetRegistry();

		const Entity house = scene.CreateEntity("house");

		for (const char* name : { "a", "b", "c", "d" })
		{
			const Entity child = scene.CreateEntity(name);
			scene.SetParent(child, house);
			registry.Get<TransformComponent>(child).SetEulerRotation({ 0.3f, 0.4f, 0.5f });
		}

		const Entity lamp = scene.CreateEntity("lamp");
		scene.SetParent(lamp, world.Find("b"));
		registry.Add<PointLightComponent>(lamp).range = 7.0f;

		scene.AddMaterialData("wood", {});
		scene.AddMaterialData("stone", {});
		registry.Add<MaterialComponent>(world.Find("c")).materials = { "wood" };

		const auto shape = Box();
		AddBody(world, "floor", shape, { 0.0f, -1.0f, 0.0f }, PhysicsMotionType::Static);
		AddBody(world, "crate", shape, { 0.0f, 3.0f, 0.0f });
		AddBody(world, "barrel", std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{ { shape }, { shape, { 0.0f, 1.0f, 0.0f } } }),
			{ 0.3f, 5.0f, 0.1f });

		registry.Add<CameraComponent>(scene.CreateEntity("first camera"));
		const Entity camera = scene.CreateEntity("camera");
		registry.Add<CameraComponent>(camera);
		scene.SetActiveCamera(camera);

		auto decal = std::make_shared<DecalMaterial>();
		decal->roughness = 0.75f;

		for (const char* name : { "stain", "other stain" })
			registry.Add<DecalComponent>(scene.CreateEntity(name)).material = decal;

		auto image = std::make_shared<DecalImage>();
		image->width = 1;
		image->height = 1;
		image->pixels = { 0xFF102030 };

		auto painted = std::make_shared<DecalMaterial>();
		painted->albedo = image;
		registry.Add<DecalComponent>(scene.CreateEntity("sign")).material = painted;

		FoliageScatterSettings scatter;
		scatter.areaMin = { -2.0f, -2.0f };
		scatter.areaMax = { 2.0f, 2.0f };
		scatter.density = 2.0f;
		scatter.cellSize = 2.0f;

		FoliageKind grass;
		grass.vertices = Foliage::CreateGrassTuft(1, 0.3f, 0.05f, 0.05f);

		const auto field = std::make_shared<const FoliageField>(Foliage::Scatter(scatter, { grass }));

		for (const char* name : { "meadow", "other meadow" })
			registry.Add<FoliageComponent>(scene.CreateEntity(name)).field = field;

		scene.AddAudioSource(scene.CreateEntity("radio"), *world.audio, world.audio->LoadClip("Assets/Audio/Clap.wav"), {});

		auto mesh = std::make_shared<AudioGeometryMesh>();
		mesh->vertices = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } };
		mesh->indices = { 0, 1, 2 };

		for (const char* name : { "wall", "door" })
			scene.AddAudioGeometry(scene.CreateEntity(name), *world.audio, mesh, AudioMaterial::Wood(), false);

		scene.AddAudioReverbVolume(scene.CreateEntity("room"), *world.audio, {});

		AddGround(world, "ground", 100.0f);
		AddGround(world, "dug ground", 200.0f);
		CHECK(TerrainEditing::Raise(scene, { { 208.0f, 8.0f }, 4.0f }, 3.0f) > 0);
		TerrainEditing::ApplyChanges(scene);

		EntityFactory::CreateMesh(scene, "paint", MeshGeometry::Create(MakeTriangle()), { 2.0f, 0.0f, 0.0f }, EntityFactory::noRotation, "triangle");

		// from outside into the house, and from inside of it to the outside
		Link& switches = registry.Add<Link>(scene.CreateEntity("switch"));
		switches.target = lamp;
		switches.others = { world.Find("crate"), Entity(), world.Find("b") };
		switches.maybe = camera;
		switches.nested = { { world.Find("a") }, { world.Find("stain") } };

		Link& inside = registry.Add<Link>(world.Find("a"));
		inside.target = world.Find("switch");
		inside.others = { lamp, world.Find("radio") };

		for (int i = 0; i < 5; i++)
			world.physics->Update(step, [&](float) { scene.StorePhysicsPoses(); });

		scene.ApplyPhysicsPoses(world.physics->GetInterpolationAlpha());
		scene.UpdateHeadless();
	}

	// a component which no type is registered for, with an entity in a struct in an array
	void AddData(World& world, Entity entity, Entity target)
	{
		DynamicObject item;
		item.Set("target", DynamicValue::Make(target));

		DynamicValue element;
		element.kind = ValueKind::Struct;
		element.object = std::move(item);

		DynamicValue items;
		items.kind = ValueKind::Array;
		items.elementKind = ValueKind::Struct;
		items.elements = { element };

		DynamicObject object;
		object.Set("items", std::move(items));

		world.GetRegistry().Add<DataComponents>(entity).components.push_back({ "FragmentTestData", std::move(object) });
	}

	Entity GetDataTarget(World& world, Entity entity)
	{
		const DynamicObject* object = world.GetRegistry().Get<DataComponents>(entity).Find("FragmentTestData");
		REQUIRE(object != nullptr);

		const DynamicValue* value = object->FindPath("items[0].target");
		REQUIRE(value != nullptr);

		return value->entity;
	}

	// everything which the description of a link can point to, as ids
	std::vector<std::uint64_t> GetLinkedIds(World& world, const std::string& name)
	{
		const Link& link = world.GetRegistry().Get<Link>(world.Find(name));

		std::vector<std::uint64_t> ids;
		const auto add = [&](Entity entity) { ids.push_back(world.scene.IsAlive(entity) ? GetEntityId(world.scene, entity) : ObjectWriter::nullEntityId); };

		add(link.target);

		for (const Entity entity : link.others)
			add(entity);

		add(link.maybe.value_or(Entity()));

		for (const SceneFragmentTest::Inner& inner : link.nested)
			add(inner.entity);

		return ids;
	}
}

TEST_SUITE("SceneFragment")
{
	TEST_CASE("Destroyed entities come back and the scene saves the same bytes")
	{
		const auto check = [](std::initializer_list<const char*> names, bool updatesBetween)
			{
				World world;
				Fill(world);

				const std::vector<std::byte> before = world.Save();
				const SceneFragment fragment = world.Capture(names);
				CHECK(fragment.GetIssues().empty());
				CHECK(fragment.GetSize() > 0);

				for (int i = 0; i < 2; i++)
				{
					for (const char* name : names)
						if (const Entity entity = world.scene.FindEntity(name); !entity.IsNull())
							world.scene.DestroyEntity(entity);

					if (updatesBetween)
						world.scene.UpdateHeadless();

					world.Restore(fragment);
					world.scene.UpdateHeadless();

					CHECK((world.Save() == before));
				}
			};

		for (const bool updatesBetween : { true, false })
		{
			CAPTURE(updatesBetween);

			check({ "house" }, updatesBetween);
			check({ "b", "d" }, updatesBetween);
			check({ "lamp", "a", "house" }, updatesBetween);
			check({ "lamp" }, updatesBetween);
			check({ "crate", "floor", "barrel" }, updatesBetween);
			check({ "camera", "switch" }, updatesBetween);
			check({ "stain", "meadow", "wall", "radio", "room" }, updatesBetween);
			check({ "other stain", "sign", "other meadow", "door" }, updatesBetween);
			check({ "ground", "dug ground", "triangle" }, updatesBetween);
			check({ "house", "floor", "crate", "barrel", "first camera", "camera", "stain", "other stain", "sign", "meadow", "other meadow",
				"radio", "wall", "door", "room", "ground", "dug ground", "triangle", "switch" }, updatesBetween);
		}
	}

	TEST_CASE("Ids, names, places among the children and shared objects stay")
	{
		World world;
		Fill(world);

		const Entity b = world.Find("b");
		const std::uint64_t id = GetEntityId(world.scene, b);
		const auto material = world.GetRegistry().Get<DecalComponent>(world.Find("stain")).material;
		const auto shape = world.GetRegistry().Get<PhysicsComponent>(world.Find("crate")).description.shape;
		const auto field = world.GetRegistry().Get<FoliageComponent>(world.Find("meadow")).field;

		const SceneFragment fragment = world.Capture({ "d", "b", "stain", "crate", "meadow" });

		const std::vector<Entity> entities = { b, world.Find("d"), world.Find("stain"), world.Find("crate"), world.Find("meadow") };
		world.Destroy(entities);
		world.scene.UpdateHeadless();

		CHECK(FindEntityById(world.scene, id).IsNull());
		CHECK_THROWS(GetEntityId(world.scene, b));

		// a new one with the same name takes neither id nor name
		const Entity newer = world.scene.CreateEntity("b");

		const SceneLoadResult result = world.Restore(fragment);
		CHECK(result.entities.size() == 6); // with the lamp below b
		CHECK(result.roots.size() == 5);

		const Entity restored = FindEntityById(world.scene, id);
		CHECK(restored == world.Find("b"));
		CHECK(GetEntityId(world.scene, newer) > id);
		CHECK(world.scene.GetDisplayName(newer) == "b (1)");

		std::vector<std::string> children;

		for (const Entity child : world.GetRegistry().Get<HierarchyComponent>(world.Find("house")).children)
			children.push_back(world.scene.GetDisplayName(child));

		CHECK((children == std::vector<std::string>{ "a", "b", "c", "d" }));

		CHECK(world.GetRegistry().Get<DecalComponent>(world.Find("stain")).material == material);
		CHECK(world.GetRegistry().Get<PhysicsComponent>(world.Find("crate")).description.shape == shape);
		CHECK(world.GetRegistry().Get<FoliageComponent>(world.Find("meadow")).field == field);

		// the roots stay sorted by age
		std::uint64_t last = 0;

		for (const Entity root : world.scene.GetRootEntities())
		{
			CHECK(GetEntityId(world.scene, root) >= last);
			last = GetEntityId(world.scene, root);
		}
	}

	TEST_CASE("References between restored entities and the others are set again")
	{
		World world;
		Fill(world);

		const std::vector<std::uint64_t> outside = GetLinkedIds(world, "switch");
		const std::vector<std::uint64_t> inside = GetLinkedIds(world, "a");

		const SceneFragment fragment = world.Capture({ "house", "crate" });
		world.Destroy(std::vector{ world.Find("house"), world.Find("crate") });
		world.scene.UpdateHeadless();

		world.Restore(fragment);

		CHECK((GetLinkedIds(world, "switch") == outside));
		CHECK((GetLinkedIds(world, "a") == inside));
	}

	TEST_CASE("What was set since stays, and what is gone is reported")
	{
		World world;
		Fill(world);

		const SceneFragment house = world.Capture({ "house" });
		world.Destroy(std::vector{ world.Find("house") });
		world.scene.UpdateHeadless();

		Link& switches = world.GetRegistry().Get<Link>(world.Find("switch"));
		switches.target = world.Find("stain");
		switches.nested.clear();

		world.Restore(house);

		CHECK(switches.target == world.Find("stain"));
		CHECK(switches.others[2] == world.Find("b"));

		// what the fragment refers to is gone now
		const SceneFragment inside = world.Capture({ "a" });
		world.Destroy(std::vector{ world.Find("a"), world.Find("switch") });
		world.scene.UpdateHeadless();

		const SceneLoadResult result = inside.Restore(world.scene, world.GetContext());
		CHECK(result.issues.size() == 1);
		CHECK(world.GetRegistry().Get<Link>(world.Find("a")).target.IsNull());
	}

	TEST_CASE("Undone one after the other, everything refers to what it did before")
	{
		World world;
		Fill(world);

		const std::vector<std::byte> before = world.Save();

		// the switch refers to the crate, which is destroyed before it
		const SceneFragment crate = world.Capture({ "crate" });
		world.Destroy(std::vector{ world.Find("crate") });
		world.scene.UpdateHeadless();

		const SceneFragment switches = world.Capture({ "switch" });
		world.Destroy(std::vector{ world.Find("switch") });
		world.scene.UpdateHeadless();

		world.Restore(switches);
		world.scene.UpdateHeadless();
		world.Restore(crate);

		CHECK((world.Save() == before));
	}

	TEST_CASE("A parent which is gone leaves its child without one")
	{
		World world;
		Fill(world);

		const SceneFragment child = world.Capture({ "b" });
		world.Destroy(std::vector{ world.Find("house") });
		world.scene.UpdateHeadless();

		const SceneLoadResult result = child.Restore(world.scene, world.GetContext());

		CHECK_FALSE(result.issues.empty());
		CHECK(world.GetRegistry().Get<HierarchyComponent>(world.Find("b")).parent.IsNull());
	}

	TEST_CASE("A restore which can't be done leaves the scene as it was")
	{
		World world;
		Fill(world);

		const std::vector<std::byte> before = world.Save();
		const SceneFragment fragment = world.Capture({ "crate", "house" });

		CHECK_THROWS_AS(fragment.Restore(world.scene, world.GetContext()), ErrorHandler::ObjectStateException);
		CHECK((world.Save() == before));

		world.Destroy(std::vector{ world.Find("crate"), world.Find("house") });
		world.scene.UpdateHeadless();

		const size_t count = world.GetRegistry().GetEntityCount();

		// without physics
		CHECK_THROWS(fragment.Restore(world.scene, { nullptr, nullptr, world.audio.get() }));
		world.scene.UpdateHeadless();
		CHECK(world.GetRegistry().GetEntityCount() == count);

		world.Restore(fragment);
		CHECK((world.Save() == before));

		CHECK_THROWS(SceneFragment::Capture(world.scene, std::vector{ Entity() }));
	}

	TEST_CASE("Without an audio system the audio components are left out")
	{
		World world;
		Fill(world);

		const SceneFragment fragment = world.Capture({ "radio" });
		world.Destroy(std::vector{ world.Find("radio") });

		const SceneLoadResult result = fragment.Restore(world.scene, { nullptr, world.physics.get() });

		CHECK_FALSE(result.issues.empty());
		CHECK_FALSE(world.GetRegistry().Has<AudioSourceComponent>(world.Find("radio")));
	}

	TEST_CASE("A material which was released comes back")
	{
		World world;
		Fill(world);

		const std::vector<std::byte> before = world.Save();
		const SceneFragment fragment = world.Capture({ "c" });

		world.Destroy(std::vector{ world.Find("c") });
		world.scene.UpdateHeadless();

		std::unordered_set<std::string> names = { "wood" };
		world.scene.ReleaseUnusedMaterials(nullptr, names);
		CHECK_FALSE(world.scene.GetMaterialData().contains("wood"));

		world.Restore(fragment);

		CHECK(world.scene.GetMaterialData().contains("wood"));
		CHECK((world.Save() == before));
	}

	TEST_CASE("A duplicate has new ids and refers to itself inside")
	{
		World world;
		Fill(world);

		const size_t count = world.GetRegistry().GetEntityCount();
		const std::vector<std::uint64_t> original = GetLinkedIds(world, "a");
		const std::vector<std::uint64_t> switches = GetLinkedIds(world, "switch");

		const Entity camera = world.scene.GetActiveCamera();
		const Entity house = world.Find("house");
		const SceneFragment fragment = world.Capture({ "house", "camera", "crate" });

		const SceneLoadResult result = fragment.Duplicate(world.scene, world.GetContext());
		CHECK(result.issues.empty());
		CHECK(result.entities.size() == 8);
		CHECK(result.roots.size() == 3);
		CHECK(world.GetRegistry().GetEntityCount() == count + 8);
		CHECK(world.scene.GetActiveCamera() == camera);

		const Entity copy = world.Find("house (1)");
		CHECK(GetEntityId(world.scene, copy) > GetEntityId(world.scene, house));
		CHECK(world.GetRegistry().Get<HierarchyComponent>(copy).children.size() == 4);

		const Link& link = world.GetRegistry().Get<Link>(world.Find("a (1)"));
		CHECK(link.target == world.Find("switch"));
		CHECK(link.others[0] == world.Find("lamp (1)"));
		CHECK(link.others[1] == world.Find("radio"));

		// neither the originals nor the others are changed
		CHECK((GetLinkedIds(world, "a") == original));
		CHECK((GetLinkedIds(world, "switch") == switches));

		// a child is copied beside its original
		const SceneLoadResult child = world.Capture({ "b" }).Duplicate(world.scene, world.GetContext());
		CHECK(world.GetRegistry().Get<HierarchyComponent>(child.roots.front()).parent == house);
		CHECK(world.GetRegistry().Get<HierarchyComponent>(house).children.back() == child.roots.front());

		// and the scene with the copies can be saved and loaded
		World loaded;
		const std::vector<std::byte> copied = world.Save();
		CHECK(SceneFile::Load(loaded.scene, copied, loaded.GetContext()).issues.empty());
		CHECK((loaded.Save() == world.Save()));
	}

	TEST_CASE("References in data of entities which stayed are set again")
	{
		World world;
		Fill(world);
		AddData(world, world.Find("switch"), world.Find("b"));

		const std::vector<std::byte> before = world.Save();
		const SceneFragment fragment = world.Capture({ "house" });

		world.Destroy(std::vector{ world.Find("house") });
		world.scene.UpdateHeadless();
		world.Restore(fragment);

		CHECK(GetDataTarget(world, world.Find("switch")) == world.Find("b"));
		CHECK((world.Save() == before));
	}

	TEST_CASE("Components without a registered type are restored and duplicated")
	{
		World world;
		Fill(world);

		// one which refers to the inside of the fragment, one to the outside
		AddData(world, world.Find("c"), world.Find("d"));
		AddData(world, world.Find("d"), world.Find("switch"));

		const std::vector<std::byte> before = world.Save();
		const SceneFragment fragment = world.Capture({ "house" });
		CHECK(fragment.GetIssues().empty());

		world.Destroy(std::vector{ world.Find("house") });
		world.scene.UpdateHeadless();
		world.Restore(fragment);

		CHECK((world.Save() == before));

		const SceneLoadResult copy = fragment.Duplicate(world.scene, world.GetContext());
		CHECK(copy.issues.empty());
		CHECK(GetDataTarget(world, world.Find("c (1)")) == world.Find("d (1)"));
		CHECK(GetDataTarget(world, world.Find("d (1)")) == world.Find("switch"));

		world.Destroy(copy.roots);
		world.scene.UpdateHeadless();

		CHECK((world.Save() == before));
	}

	TEST_CASE("Skins and joint attachments keep their animator")
	{
		World world;
		const Entity model = world.scene.AddModelFromFile(fox.c_str());
		const Entity skin = world.GetRegistry().Get<HierarchyComponent>(model).children.empty() ? Entity() : [&]()
			{
				Entity found;
				world.GetRegistry().ForEach<SkinComponent>([&](Entity entity, const SkinComponent&) { found = entity; });

				return found;
			}();
		REQUIRE_FALSE(skin.IsNull());

		const Entity animator = world.GetRegistry().Get<SkinComponent>(skin).animator;

		const Entity held = world.scene.CreateEntity("held");
		world.GetRegistry().Add<JointAttachmentComponent>(held).animator = animator;
		world.scene.UpdateHeadless();

		const std::vector<std::byte> before = world.Save();
		const std::uint64_t animatorId = GetEntityId(world.scene, animator);
		const std::uint64_t skinId = GetEntityId(world.scene, skin);

		for (const Entity captured : { animator, skin, held })
		{
			const Entity current = captured == animator ? FindEntityById(world.scene, animatorId)
				: captured == skin ? FindEntityById(world.scene, skinId) : world.Find("held");

			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector{ current });
			world.scene.DestroyEntity(current);
			world.scene.UpdateHeadless();

			world.Restore(fragment);
			world.scene.UpdateHeadless();

			CHECK((world.Save() == before));
		}

		const Entity restored = FindEntityById(world.scene, animatorId);
		const SceneLoadResult copy = SceneFragment::Capture(world.scene, std::vector{ restored }).Duplicate(world.scene, world.GetContext());

		size_t skins = 0;

		for (const Entity entity : copy.entities)
			if (const SkinComponent* component = world.GetRegistry().TryGet<SkinComponent>(entity))
			{
				CHECK(component->animator != restored);
				CHECK(std::ranges::contains(copy.entities, component->animator));
				skins++;
			}

		CHECK(skins > 0);
		CHECK(world.GetRegistry().Get<JointAttachmentComponent>(world.Find("held")).animator == restored);
	}

	TEST_CASE("Random sequences of destroying, duplicating and undoing give the bytes of before")
	{
		struct Step
		{
			std::vector<std::byte> before;
			std::optional<SceneFragment> fragment; // of destroyed entities
			std::vector<std::uint64_t> copies; // ids of the roots of a duplicate
		};

		for (unsigned int seed = 1; seed <= 6; seed++)
		{
			CAPTURE(seed);

			World world;
			Fill(world);

			std::mt19937 random(seed);
			std::vector<Step> steps;

			const auto pick = [&]()
				{
					std::vector<Entity> alive;
					world.GetRegistry().ForEach<NameComponent>([&](Entity entity, const NameComponent&) { alive.push_back(entity); });
					std::ranges::sort(alive, {}, [&](Entity entity) { return GetEntityId(world.scene, entity); });
					std::ranges::shuffle(alive, random);
					alive.resize((std::min)(alive.size(), size_t{ 1 } + random() % 5));

					return alive;
				};

			const auto undo = [&]()
				{
					Step& last = steps.back();

					if (last.fragment)
						world.Restore(*last.fragment);
					else
					{
						// by id, since handles change when an entity is destroyed and restored
						for (const std::uint64_t id : last.copies)
							world.scene.DestroyEntity(FindEntityById(world.scene, id));
					}

					world.scene.UpdateHeadless();
					REQUIRE((world.Save() == last.before));
					steps.pop_back();
				};

			for (int i = 0; i < 40; i++)
			{
				CAPTURE(i);

				const unsigned int action = random() % 5;

				if ((action >= 3 && !steps.empty()) || world.GetRegistry().GetEntityCount() == 0)
				{
					undo();
					continue;
				}

				Step record{ world.Save() };
				const std::vector<Entity> picked = pick();
				SceneFragment fragment = SceneFragment::Capture(world.scene, picked);

				if (action == 2)
				{
					const SceneLoadResult result = fragment.Duplicate(world.scene, world.GetContext());
					CHECK(result.issues.empty());

					for (const Entity root : result.roots)
						record.copies.push_back(GetEntityId(world.scene, root));
				}
				else
				{
					world.Destroy(picked);
					record.fragment = std::move(fragment);
				}

				world.scene.UpdateHeadless();
				steps.push_back(std::move(record));
			}

			while (!steps.empty())
				undo();
		}
	}
}
