// prefabs: making them from entities and adding copies of them, without a GPU
#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "HeadlessApplication.h"
#include "Importer/TypeImporter.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentTypes.h"
#include "Scene/Decals.h"
#include "Scene/EntityFactory.h"
#include "Scene/ModelShapes.h"
#include "Scene/Prefab.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>

namespace PrefabTest
{
	// a component of a game which refers to entities
	struct Link
	{
		Entity other;
	};

	void Describe(TypeBuilder<Link>& type)
	{
		type.SetName("PrefabTestLink");
		type.Field("other", &Link::other);
	}
}

namespace
{
	using PrefabTest::Link;

	const std::string duck = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";

	constexpr float step = 0.02f;

	void RegisterLink()
	{
		static const bool isRegistered = []()
			{
				ComponentTypes::Register<Link>();
				return true;
			}();

		static_cast<void>(isRegistered);
	}

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		World()
		{
			RegisterLink();
		}

		World(const World&) = delete;
		World& operator=(const World&) = delete;

		SceneLoadContext GetContext(const AssetLibrary* library = nullptr) const
		{
			SceneLoadContext context{ nullptr, physics.get(), audio.get() };
			context.assets = library;

			return context;
		}

		Registry& GetRegistry()
		{
			return scene.GetRegistry();
		}

		TransformComponent& GetTransform(Entity entity)
		{
			return GetRegistry().Get<TransformComponent>(entity);
		}

		Entity Create(const std::string& name, DirectX::XMFLOAT3 position = {}, Entity parent = {})
		{
			const Entity entity = scene.CreateEntity(name);
			GetTransform(entity).SetPosition(position);

			if (!parent.IsNull())
				scene.SetParent(entity, parent);

			return entity;
		}

		size_t CountEntities()
		{
			scene.UpdateHeadless();
			return GetRegistry().GetEntityCount();
		}
	};

	PhysicsComponent& AddBody(World& world, Entity entity, PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });
		description.motionType = motionType;
		description.reportsContacts = true;

		return world.scene.AddPhysicsBody(entity, *world.physics, description);
	}

	MaterialData Colored(float red)
	{
		MaterialData data;
		data.properties.albedo = { red, 0.5f, 0.5f };
		data.properties.roughness = 0.5f;
		data.properties.metalness = 0.0f;
		data.properties.reflective = { 1.0f, 1.0f, 1.0f };

		return data;
	}

	// as a loaded scene has it without a GPU
	Entity CreateBox(World& world, const std::string& name, const std::string& material)
	{
		const Entity box = world.Create(name);
		world.GetRegistry().Add<PrimitiveComponent>(box);
		world.GetRegistry().Add<MeshSourceComponent>(box).meshes.resize(1);
		world.GetRegistry().Add<MaterialComponent>(box).materials = { material };

		return box;
	}

	// five entities: a moving body with a light, a box with a material, a linked one and one below that
	Entity CreateThing(World& world)
	{
		const Entity root = world.Create("thing", { 1.0f, 2.0f, 3.0f });
		world.GetTransform(root).SetScale({ 2.0f, 2.0f, 2.0f });

		PhysicsComponent& body = AddBody(world, root);
		body.body->SetLinearVelocity({ 3.0f, 0.0f, 0.0f });
		body.body->SetAngularVelocity({ 0.0f, 0.0f, 1.0f });

		const Entity light = world.Create("light", { 0.0f, 1.0f, 0.0f }, root);
		world.GetRegistry().Add<PointLightComponent>(light);

		const Entity box = CreateBox(world, "box", "paint");
		world.scene.SetParent(box, root);
		world.scene.AddMaterialData("paint", Colored(0.9f));

		const Entity linked = world.Create("linked", { 1.0f, 0.0f, 0.0f }, root);
		world.GetRegistry().Add<Link>(linked, Link{ box });

		const Entity leaf = world.Create("leaf", { 0.0f, 0.0f, 1.0f }, linked);
		world.GetRegistry().Add<Link>(leaf, Link{ root });

		return root;
	}

	std::shared_ptr<Prefab> MakePrefab(World& world, Entity root)
	{
		const PrefabCreateResult result = Prefab::CreateFromEntity(world.scene, root);

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.empty());

		return result.prefab;
	}

	PrefabInstance Add(World& world, Prefab& prefab, const PrefabPlacement& placement = {}, const AssetLibrary* library = nullptr)
	{
		PrefabInstance instance = prefab.Instantiate(world.scene, world.GetContext(library), placement);

		for (const std::string& issue : instance.issues)
			MESSAGE(issue);

		return instance;
	}

	bool IsNear(const DirectX::XMFLOAT3& first, const DirectX::XMFLOAT3& second)
	{
		return std::fabs(first.x - second.x) < 0.001f && std::fabs(first.y - second.y) < 0.001f && std::fabs(first.z - second.z) < 0.001f;
	}

	Entity FindIn(World& world, const PrefabInstance& instance, const std::string& name)
	{
		for (const Entity entity : instance.entities)
			if (world.scene.GetDisplayName(entity).starts_with(name))
				return entity;

		FAIL("no entity named ", name);
		return {};
	}

	struct TemporaryFolder
	{
		std::filesystem::path path;

		explicit TemporaryFolder(const std::string& name)
			:
			path(std::filesystem::temp_directory_path() / ("teleios_prefab_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}

		TemporaryFolder(const TemporaryFolder&) = delete;
		TemporaryFolder& operator=(const TemporaryFolder&) = delete;

		~TemporaryFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};

	// a library which has the prefab as Assets/Prefabs/<name>.prefab with the id
	void WriteLibrary(const std::filesystem::path& folder, const std::string& name, std::uint64_t id, const Prefab& prefab)
	{
		AssetInfo info;
		info.id = AssetId(id);
		info.type = AssetType::Prefab;
		info.path = "Assets/Prefabs/" + name + ".prefab";
		info.fileName = info.id.ToString();

		AssetFile::Write(folder / info.fileName, AssetType::Prefab, SceneFile::version, prefab.GetData());
		AssetIndex::Save(folder, std::vector<AssetInfo>{ info });
	}
}

TEST_SUITE("Prefabs")
{
	TEST_CASE("A prefab comes out of its instances with the same bytes")
	{
		World original;
		const Entity root = CreateThing(original);
		original.Create("outside");
		original.scene.AddMaterialData("unused", Colored(0.1f));

		const std::shared_ptr<Prefab> prefab = MakePrefab(original, root);

		World loaded;
		const PrefabInstance instance = Add(loaded, *prefab);

		CHECK(instance.issues.empty());
		CHECK(instance.entities.size() == 5);
		CHECK(loaded.CountEntities() == 5);
		CHECK(loaded.scene.GetMaterialData().size() == 1);
		CHECK(loaded.scene.GetMaterialData().contains("paint"));
		CHECK_FALSE(loaded.GetRegistry().Has<PrefabComponent>(instance.root));

		CHECK((MakePrefab(loaded, instance.root)->GetData() == prefab->GetData()));
		CHECK((Prefab::FromData(prefab->GetData())->GetData() == prefab->GetData()));

		const TemporaryFolder folder("file");
		prefab->SaveToFile(folder.path / "thing.prefab");
		CHECK((Prefab::LoadFromFile(folder.path / "thing.prefab")->GetData() == prefab->GetData()));
	}

	TEST_CASE("Instances are copies whose references point into themselves")
	{
		World world;
		const std::shared_ptr<Prefab> prefab = MakePrefab(world, CreateThing(world));

		const PrefabInstance first = Add(world, *prefab);
		const PrefabInstance second = Add(world, *prefab);

		for (const PrefabInstance* instance : { &first, &second })
		{
			CHECK(world.GetRegistry().Get<Link>(FindIn(world, *instance, "linked")).other == FindIn(world, *instance, "box"));
			CHECK(world.GetRegistry().Get<Link>(FindIn(world, *instance, "leaf")).other == instance->root);
		}

		for (size_t i = 0; i < first.entities.size(); i++)
			CHECK(world.GetRegistry().Get<IdComponent>(first.entities[i]).id != world.GetRegistry().Get<IdComponent>(second.entities[i]).id);

		CHECK(world.GetRegistry().Get<PhysicsComponent>(first.root).description.shape
			== world.GetRegistry().Get<PhysicsComponent>(second.root).description.shape);
	}

	TEST_CASE("An instance goes to its place with its velocities")
	{
		World original;
		const Entity root = CreateThing(original);
		const std::shared_ptr<Prefab> prefab = MakePrefab(original, root);

		World world;

		// without a place the saved transform
		const PrefabInstance saved = Add(world, *prefab);
		CHECK(IsNear(world.GetTransform(saved.root).GetPosition(), { 1.0f, 2.0f, 3.0f }));

		// a quarter turn around Y takes X to -Z
		PrefabPlacement placement;
		placement.position = DirectX::XMFLOAT3{ 10.0f, 5.0f, 0.0f };
		placement.rotation = DirectX::XMFLOAT4{ 0.0f, std::sqrt(0.5f), 0.0f, std::sqrt(0.5f) };

		const PrefabInstance placed = Add(world, *prefab, placement);
		const PhysicsBody& body = *world.GetRegistry().Get<PhysicsComponent>(placed.root).body;

		CHECK(IsNear(world.GetTransform(placed.root).GetPosition(), { 10.0f, 5.0f, 0.0f }));
		CHECK(IsNear(world.GetTransform(placed.root).GetScale(), { 2.0f, 2.0f, 2.0f }));
		CHECK(IsNear(body.GetPose().position, { 10.0f, 5.0f, 0.0f }));
		CHECK(IsNear(body.GetLinearVelocity(), { 0.0f, 0.0f, -3.0f }));
		CHECK(IsNear(body.GetAngularVelocity(), { 1.0f, 0.0f, 0.0f }));

		// below a parent, where there is no body
		const Entity parent = world.Create("parent", { 0.0f, 100.0f, 0.0f });
		placement.parent = parent;

		const PrefabInstance child = Add(world, *prefab, placement);

		CHECK(world.GetRegistry().Get<HierarchyComponent>(child.root).parent == parent);
		CHECK_FALSE(world.GetRegistry().Has<PhysicsComponent>(child.root));
		CHECK(child.issues.size() == 1);

		world.scene.UpdateHeadless();

		CHECK(IsNear(world.GetTransform(child.root).GetWorldPosition(), { 10.0f, 105.0f, 0.0f }));
	}

	TEST_CASE("Bodies and volumes are made at the place of the instance")
	{
		World original;
		const Entity root = original.Create("crate");
		AddBody(original, root);

		const Entity room = original.Create("room", {}, root);
		original.scene.AddAudioReverbVolume(room, *original.audio);

		const std::shared_ptr<Prefab> prefab = MakePrefab(original, root);

		PhysicsWorldOptions options;
		options.SetGravity({ 0.0f, 0.0f, 0.0f });

		World world;
		world.physics = PhysicsWorld::Create(options);

		std::vector<PhysicsContactEvent> contacts;
		world.physics->SetContactHandler([&contacts](const PhysicsContactEvent& event) { contacts.push_back(event); });

		// something where the prefab was saved
		AddBody(world, world.Create("ground"));

		PrefabPlacement placement;
		placement.position = DirectX::XMFLOAT3{ 20.0f, 0.0f, 0.0f };

		const PrefabInstance instance = Add(world, *prefab, placement);

		for (int i = 0; i < 20; i++)
			world.physics->Update(step);

		CHECK(contacts.empty());
		CHECK(IsNear(world.GetRegistry().Get<AudioReverbVolumeComponent>(FindIn(world, instance, "room")).volume->GetPose().position,
			{ 20.0f, 0.0f, 0.0f }));
	}

	TEST_CASE("Instances share models, shapes and clips, also after all of them are gone")
	{
		std::shared_ptr<Prefab> prefab;
		{
			World original;
			const Entity root = original.scene.AddModelFromFile(fox.c_str(), 0.01f);
			AddBody(original, root);

			const Entity sound = original.Create("sound", {}, root);
			original.scene.AddAudioSource(sound, *original.audio, original.audio->LoadClip("Assets/Audio/Clap.wav"));

			const Entity mark = original.Create("mark", {}, root);
			original.GetRegistry().Add<DecalComponent>(mark).material = std::make_shared<DecalMaterial>();

			prefab = MakePrefab(original, root);
		}

		World world;

		const PrefabInstance first = Add(world, *prefab);
		const std::shared_ptr<const AnimationSet> animations = world.GetRegistry().Get<AnimatorComponent>(first.root).GetAnimations();
		const std::shared_ptr<const PhysicsShape> shape = world.GetRegistry().Get<PhysicsComponent>(first.root).description.shape;
		const AnimationSet* pSet = animations.get();

		CHECK(world.GetRegistry().Count<SkinComponent>() == 1);

		const std::shared_ptr<AudioClip> clip = world.GetRegistry().Get<AudioSourceComponent>(FindIn(world, first, "sound")).clip;
		const std::shared_ptr<const DecalMaterial> material = world.GetRegistry().Get<DecalComponent>(FindIn(world, first, "mark")).material;

		// nothing of the scene keeps them anymore
		world.scene.DestroyEntity(first.root);
		CHECK(world.CountEntities() == 0);

		const PrefabInstance second = Add(world, *prefab);
		CHECK(world.GetRegistry().Get<AnimatorComponent>(second.root).GetAnimations().get() == pSet);
		CHECK(world.GetRegistry().Get<PhysicsComponent>(second.root).description.shape == shape);
		CHECK(world.GetRegistry().Get<AudioSourceComponent>(FindIn(world, second, "sound")).clip == clip);
		CHECK(world.GetRegistry().Get<DecalComponent>(FindIn(world, second, "mark")).material == material);

		// another audio system gets clips of its own
		World other;
		const PrefabInstance third = Add(other, *prefab);
		CHECK(other.GetRegistry().Get<AudioSourceComponent>(FindIn(other, third, "sound")).clip != clip);

		const Entity skin = [&]()
			{
				for (const Entity entity : second.entities)
					if (world.GetRegistry().Has<SkinComponent>(entity))
						return entity;

				return Entity();
			}();

		REQUIRE_FALSE(skin.IsNull());
		CHECK(world.GetRegistry().Get<SkinComponent>(skin).animator == second.root);
	}

	TEST_CASE("References out of a prefab are left out and told")
	{
		World world;
		const Entity root = world.Create("root");
		const Entity outside = world.Create("outside");
		world.GetRegistry().Add<Link>(root, Link{ outside });

		const PrefabCreateResult result = Prefab::CreateFromEntity(world.scene, root);

		REQUIRE(result.issues.size() == 1);
		CHECK(result.issues[0].find("outside") != std::string::npos);
		CHECK(result.issues[0].find("PrefabTestLink") != std::string::npos);

		const PrefabInstance instance = Add(world, *result.prefab);
		CHECK(world.GetRegistry().Get<Link>(instance.root).other.IsNull());
	}

	TEST_CASE("Instances remember their prefab, also in scene files and inside of prefabs")
	{
		const TemporaryFolder folder("library");

		World original;
		WriteLibrary(folder.path, "inner", 7, *MakePrefab(original, original.Create("inner")));

		const AssetLibrary library(folder.path);
		const std::shared_ptr<Prefab> inner = Prefab::GetShared("Assets/Prefabs/inner.prefab", &library);

		CHECK(Prefab::GetShared(AssetId(7), &library) == inner);
		CHECK(inner->GetAsset().id == 7);

		World world;
		const Entity house = world.Create("house");
		const PrefabInstance instance = Add(world, *inner, { .parent = house }, &library);

		CHECK(world.GetRegistry().Get<PrefabComponent>(instance.root).prefab.id == 7);

		// a prefab made of an instance doesn't become its own origin
		CHECK((Prefab::CreateFromEntity(world.scene, instance.root, &library).prefab->GetData() == inner->GetData()));

		// one inside of another keeps it
		const std::shared_ptr<Prefab> outer = Prefab::CreateFromEntity(world.scene, house, &library).prefab;

		World other;
		const PrefabInstance copy = Add(other, *outer, {}, &library);
		CHECK_FALSE(other.GetRegistry().Has<PrefabComponent>(copy.root));
		CHECK(other.GetRegistry().Get<PrefabComponent>(FindIn(other, copy, "inner")).prefab.id == 7);

		const SceneSaveResult saved = SceneFile::Save(world.scene, &library);
		CHECK(saved.issues.empty());

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, loaded.GetContext(&library));
		CHECK(result.issues.empty());

		const PrefabComponent& origin = loaded.GetRegistry().Get<PrefabComponent>(loaded.scene.FindEntity("inner"));
		CHECK(origin.prefab.id == 7);
		CHECK(origin.prefab.path == "Assets/Prefabs/inner.prefab");
	}

	TEST_CASE("Damaged content throws and leaves nothing behind")
	{
		World original;
		const std::shared_ptr<Prefab> prefab = MakePrefab(original, CreateThing(original));
		const std::vector<std::byte>& data = prefab->GetData();

		World world;
		size_t refused = 0;

		// cut off anywhere
		for (size_t size = 0; size < data.size(); size += 7)
		{
			try
			{
				Prefab::FromData({ data.begin(), data.begin() + static_cast<std::ptrdiff_t>(size) })->Instantiate(world.scene, world.GetContext());
			}
			catch (const ErrorHandler::InternalException&)
			{
				refused++;
			}
		}

		CHECK(refused == (data.size() + 6) / 7);
		CHECK(world.CountEntities() == 0);

		// a scene is no prefab, and a prefab has one root
		CHECK_THROWS_AS(Prefab::FromData(SceneFile::Save(original.scene).data), ErrorHandler::InternalException);

		// without what its components need
		CHECK_THROWS_AS(prefab->Instantiate(world.scene), ErrorHandler::Exception);
		CHECK(world.CountEntities() == 0);
	}

	TEST_CASE("The importer takes prefabs and refuses damaged ones")
	{
		const TemporaryFolder folder("importer");

		World world;
		const std::shared_ptr<Prefab> prefab = MakePrefab(world, CreateThing(world));

		prefab->SaveToFile(folder.path / "good.prefab");

		std::vector<std::byte> cut = prefab->GetData();
		cut.resize(cut.size() - 3);
		AssetFile::Write(folder.path / "damaged.prefab", AssetType::Prefab, SceneFile::version, cut);
		AssetFile::Write(folder.path / "scene.prefab", AssetType::Prefab, SceneFile::version, SceneFile::Save(world.scene).data);

		const ObjectSource* pSource = nullptr;

		for (const ObjectSource& source : GetObjectSources())
			if (source.extension == ".prefab")
				pSource = &source;

		REQUIRE(pSource != nullptr);
		CHECK(pSource->importer.type == AssetType::Prefab);

		const auto import = [&](const char* name)
			{
				AssetListEntry entry;
				entry.path = name;
				entry.type = AssetType::Prefab;

				return pSource->importer.import(folder.path, entry);
			};

		CHECK((import("good.prefab").content == prefab->GetData()));
		CHECK_THROWS_AS(import("damaged.prefab"), ErrorHandler::InternalException);
		CHECK_THROWS_AS(import("scene.prefab"), ErrorHandler::InternalException);
	}

	TEST_CASE("An instance leaves settings, camera and materials of the scene alone")
	{
		World original;
		const Entity camera = EntityFactory::CreateCamera(original.scene);
		const Entity box = CreateBox(original, "box", "paint");
		original.scene.SetParent(box, camera);
		original.scene.AddMaterialData("paint", Colored(0.9f));

		const std::shared_ptr<Prefab> prefab = MakePrefab(original, camera);

		// into a scene with nothing in it
		World world;
		world.scene.SetTimeScale(0.5f);
		world.scene.GetEnvironment().fog.density = 0.25f;
		world.scene.AddMaterialData("paint", Colored(0.1f));

		const PrefabInstance instance = Add(world, *prefab);

		CHECK(world.scene.GetTimeScale() == 0.5f);
		CHECK(world.scene.GetEnvironment().fog.density == 0.25f);
		CHECK(world.scene.GetActiveCamera().IsNull());
		CHECK(world.scene.GetMaterialData().at("paint").properties.albedo.x == 0.1f);
		CHECK(world.GetRegistry().Has<CameraComponent>(instance.root));
	}
}

// run with: Tests.exe -ts=PrefabTiming --no-skip
TEST_SUITE("PrefabTiming" * doctest::skip(true))
{
	TEST_CASE("Prefab timing")
	{
		const auto measure = [](const std::string& name, Prefab& prefab)
			{
				World world;
				using Clock = std::chrono::steady_clock;

				const auto start = Clock::now();
				prefab.Instantiate(world.scene, world.GetContext());
				const auto first = Clock::now();

				constexpr int count = 1000;

				for (int i = 0; i < count; i++)
					prefab.Instantiate(world.scene, world.GetContext(), { .position = DirectX::XMFLOAT3{ 3.0f * static_cast<float>(i), 0.0f, 0.0f } });

				const auto end = Clock::now();

				MESSAGE(name, ": first ", std::chrono::duration<double, std::milli>(first - start).count(), " ms, further ",
					std::chrono::duration<double, std::milli>(end - first).count() / count, " ms each");
			};

		std::vector<std::byte> simple;
		std::vector<std::byte> model;
		std::vector<std::byte> animated;
		{
			World original;
			simple = MakePrefab(original, CreateThing(original))->GetData();

			const Entity ducks = original.scene.AddModelFromFile(duck.c_str(), 1.0f);

			PhysicsBodyDescription description;
			description.shape = ModelShapes::GetShared(original.GetRegistry(), ducks, ModelShapeType::Convex);
			original.scene.AddPhysicsBody(ducks, *original.physics, description);

			model = MakePrefab(original, ducks)->GetData();

			const Entity foxes = original.scene.AddModelFromFile(fox.c_str(), 0.01f);
			animated = MakePrefab(original, foxes)->GetData();
		}

		measure("5 entities with a body", *Prefab::FromData(simple));
		measure("imported model with a body", *Prefab::FromData(model));
		measure("animated model", *Prefab::FromData(animated));
	}
}
