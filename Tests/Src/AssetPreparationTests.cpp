// loading of models, prefabs and scenes in the background, without a GPU
#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Audio/AudioSystem.h"
#include "HeadlessApplication.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/AssetPreparation.h"
#include "Scene/EntityFactory.h"
#include "Scene/ModelData.h"
#include "Scene/ModelShapes.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/AudioSourceComponent.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace
{
	const std::string duck = "Assets/Models/glTF/Duck/glTF/Duck.gltf";
	const std::string fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";
	const std::string cube = "Assets/Models/glTF/AnimatedCube/glTF/AnimatedCube.gltf";

	constexpr std::uint64_t sceneId = 0x51u;
	constexpr std::uint64_t prefabId = 0x52u;

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		std::unique_ptr<AudioSystem> audio = AudioSystem::Create(HeadlessApplication::GetOfflineAudioOptions());
		Scene scene;

		World() = default;
		World(const World&) = delete;
		World& operator=(const World&) = delete;

		SceneLoadContext GetContext(const AssetLibrary* library = nullptr) const
		{
			SceneLoadContext context{ nullptr, physics.get(), audio.get() };
			context.assets = library;

			return context;
		}
	};

	std::vector<std::byte> Save(const World& world)
	{
		const SceneSaveResult result = SceneFile::Save(world.scene);

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.empty());

		return result.data;
	}

	void AddBody(World& world, Entity entity, std::shared_ptr<const PhysicsShape> shape)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = PhysicsMotionType::Static;

		world.scene.AddPhysicsBody(entity, *world.physics, description);
	}

	// models with animations, shapes of models and shapes which have to be cooked, and a sound
	Entity Fill(World& world)
	{
		const Entity duckRoot = world.scene.AddModelFromFile(duck.c_str(), 1.0f);
		world.scene.AddModelsFromFile(fox.c_str(), 0.01f, 2);
		world.scene.AddModelFromFile(cube.c_str(), 2.0f);

		const std::vector<DirectX::XMFLOAT3> points = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
		const std::vector<std::uint32_t> indices = { 0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3 };

		AddBody(world, world.scene.CreateEntity("model mesh"), ModelShapes::GetShared({ duck, 1.0f, ModelShapeType::Mesh }));
		AddBody(world, world.scene.CreateEntity("model hulls"), ModelShapes::GetShared({ duck, 2.0f, ModelShapeType::ConvexParts }));
		AddBody(world, world.scene.CreateEntity("hull"), std::make_shared<PhysicsConvexShape>(points));
		AddBody(world, world.scene.CreateEntity("triangles"), std::make_shared<PhysicsMeshShape>(points, indices));
		AddBody(world, world.scene.CreateEntity("pyramid"), std::make_shared<PhysicsPyramidShape>(DirectX::XMFLOAT3{ 1.0f, 1.0f, 1.0f }));

		// so that the prefab of the duck has a cooked shape and a sound
		AddBody(world, duckRoot, std::make_shared<PhysicsConvexShape>(points));

		const Entity child = world.scene.CreateEntity("child of the duck");
		world.scene.SetParent(child, duckRoot);

		world.scene.AddAudioSource(child, *world.audio, world.audio->LoadClip("Assets/Audio/Clap.wav"));

		EntityFactory::CreatePointLight(world.scene);
		world.scene.UpdateHeadless();

		return duckRoot;
	}

	// a folder with a scene and a prefab, made once
	struct Content
	{
		std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_preparation";

		Content()
		{
			std::filesystem::create_directories(path);

			World world;
			const Entity root = Fill(world);

			const PrefabCreateResult prefab = Prefab::CreateFromEntity(world.scene, root);
			REQUIRE(prefab.prefab != nullptr);

			std::vector<AssetInfo> infos;

			const auto add = [&](std::uint64_t id, AssetType type, const std::string& name, std::span<const std::byte> data)
				{
					AssetInfo info;
					info.id = AssetId(id);
					info.type = type;
					info.path = name;
					info.fileName = info.id.ToString();

					AssetFile::Write(path / info.fileName, type, SceneFile::version, data);
					infos.push_back(std::move(info));
				};

			const std::vector<std::byte> scene = Save(world);

			add(sceneId, AssetType::Scene, "Assets/Scenes/all.scene", scene);
			add(prefabId, AssetType::Prefab, "Assets/Prefabs/duck.prefab", prefab.prefab->GetData());
			add(0x53u, AssetType::Scene, "Assets/Scenes/cut.scene", std::span(scene).first(scene.size() / 2));

			AssetIndex::Save(path, infos);

			{
				std::ofstream damaged(path / "damaged.gltf", std::ios::binary);
				damaged << "{ this is no model";
			}
		}

		Content(const Content&) = delete;
		Content& operator=(const Content&) = delete;

		~Content()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};

	const std::filesystem::path& GetContentFolder()
	{
		static const Content content;

		return content.path;
	}

	// runs the main thread like a frame does, until the preparation is done
	void Finish(JobSystem& jobs, AssetPreparation& preparation)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
		float progress = 0.0f;

		while (!preparation.IsDone())
		{
			jobs.UpdateMainThread(0.002f);

			const float next = preparation.GetProgress();
			CHECK(next >= progress);
			CHECK(next <= 1.0f);
			progress = next;

			REQUIRE(std::chrono::steady_clock::now() < end);
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}

		CHECK(preparation.GetProgress() == 1.0f);
	}

	struct Loaded
	{
		std::vector<std::byte> data;
		std::vector<std::string> issues;
		size_t entityCount = 0;
	};

	Loaded LoadScene(const AssetLibrary& library, JobSystem* jobs = nullptr)
	{
		World world;
		world.scene.SetJobSystem(jobs);

		const SceneLoadResult result = SceneFile::LoadAsset(world.scene, AssetId(sceneId), world.GetContext(&library));
		world.scene.UpdateHeadless();

		return { Save(world), result.issues, result.entities.size() };
	}

	Loaded InstantiatePrefab(const AssetLibrary& library, JobSystem* jobs = nullptr)
	{
		World world;
		world.scene.SetJobSystem(jobs);

		const PrefabInstance instance = Prefab::GetShared(AssetId(prefabId), &library)->Instantiate(world.scene, world.GetContext(&library));
		world.scene.UpdateHeadless();

		return { Save(world), instance.issues, instance.entities.size() };
	}

	void CheckSame(const Loaded& first, const Loaded& second)
	{
		CHECK(first.entityCount == second.entityCount);
		CHECK((first.issues == second.issues));
		CHECK((first.data == second.data));
	}
}

TEST_SUITE("AssetPreparation")
{
	TEST_CASE("A prepared model is added like a loaded one")
	{
		std::vector<std::byte> expected;

		{
			World world;
			world.scene.AddModelFromFile(fox.c_str(), 0.01f);
			world.scene.UpdateHeadless();
			expected = Save(world);
		}

		JobSystem jobs(4);
		World world;
		const ModelShapeType shapes[] = { ModelShapeType::Convex };

		AssetPreparation preparation = AssetPreparation::PrepareModel(jobs, world.GetContext(), fox, 0.01f);
		AssetPreparation withShapes = AssetPreparation::PrepareModel(jobs, world.GetContext(), duck, 3.0f, shapes);

		CHECK(preparation.IsValid());
		CHECK_FALSE(AssetPreparation().IsValid());
		CHECK_FALSE(AssetPreparation().IsDone());

		Finish(jobs, preparation);
		Finish(jobs, withShapes);

		CHECK_FALSE(preparation.HasFailed());
		CHECK(preparation.GetError().empty());
		CHECK_FALSE(withShapes.HasFailed());

		// both are held by the handles
		CHECK(ModelContent::LoadShared(fox).use_count() > 1);
		CHECK(ModelShapes::FindShared({ duck, 3.0f, ModelShapeType::Convex }) != nullptr);

		world.scene.AddModelFromFile(fox.c_str(), 0.01f);
		world.scene.UpdateHeadless();

		CHECK((Save(world) == expected));

		withShapes = {};
		CHECK(ModelShapes::FindShared({ duck, 3.0f, ModelShapeType::Convex }) == nullptr);
	}

	TEST_CASE("A model is read once however many load it")
	{
		JobSystem jobs(4);
		std::vector<Job<std::shared_ptr<const ModelData>>> loads;

		for (int i = 0; i < 16; i++)
			loads.push_back(jobs.Run([]() { return ModelContent::LoadShared(fox); }));

		const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(fox);

		for (const Job<std::shared_ptr<const ModelData>>& load : loads)
		{
			load.Wait();
			CHECK((load.Get() == model));
		}
	}

	TEST_CASE("A prepared scene is loaded like without preparing")
	{
		const AssetLibrary library(GetContentFolder());
		const Loaded expected = LoadScene(library);

		CHECK(expected.issues.empty());
		CHECK(expected.entityCount > 10);

		JobSystem jobs(4);

		World world;
		AssetPreparation preparation = AssetPreparation::PrepareScene(jobs, world.GetContext(&library), "Assets/Scenes/all.scene");

		Finish(jobs, preparation);
		CHECK_FALSE(preparation.HasFailed());

		CheckSame(LoadScene(library), expected);
		// what was prepared is taken by the first load
		CheckSame(LoadScene(library), expected);

		// and with a job system, which the load waits for
		CheckSame(LoadScene(library, &jobs), expected);
	}

	TEST_CASE("A prepared prefab is instantiated like without preparing")
	{
		const AssetLibrary library(GetContentFolder());
		const AssetLibrary other(GetContentFolder());
		const Loaded expected = InstantiatePrefab(other);

		CHECK(expected.issues.empty());
		CHECK(expected.entityCount >= 2);

		JobSystem jobs(4);

		{
			World world;
			AssetPreparation preparation = AssetPreparation::PreparePrefab(jobs, world.GetContext(&library), AssetId(prefabId));

			Finish(jobs, preparation);
			CHECK_FALSE(preparation.HasFailed());

			CheckSame(InstantiatePrefab(library), expected);
		}

		const AssetLibrary third(GetContentFolder());
		CheckSame(InstantiatePrefab(third, &jobs), expected);
	}

	TEST_CASE("Several preparations of one asset, and a load in between")
	{
		const AssetLibrary library(GetContentFolder());
		const Loaded expected = LoadScene(library);

		JobSystem jobs(4);
		World world;

		std::vector<AssetPreparation> preparations;

		for (int i = 0; i < 3; i++)
		{
			preparations.push_back(AssetPreparation::PrepareScene(jobs, world.GetContext(&library), AssetId(sceneId)));
			preparations.push_back(AssetPreparation::PreparePrefab(jobs, world.GetContext(&library), AssetId(prefabId)));
			preparations.push_back(AssetPreparation::PrepareModel(jobs, world.GetContext(&library), fox, 0.01f));
		}

		for (int i = 0; i < 5; i++)
			jobs.UpdateMainThread(0.002f);

		CheckSame(LoadScene(library), expected);

		for (AssetPreparation& preparation : preparations)
		{
			Finish(jobs, preparation);
			CHECK_FALSE(preparation.HasFailed());
		}

		CheckSame(LoadScene(library), expected);
		CheckSame(LoadScene(library, &jobs), expected);
	}

	TEST_CASE("Waiting finishes a preparation on the calling thread")
	{
		const AssetLibrary library(GetContentFolder());
		JobSystem jobs(1);
		World world;

		AssetPreparation preparation = AssetPreparation::PrepareScene(jobs, world.GetContext(&library), AssetId(sceneId));
		preparation.Wait();

		CHECK(preparation.IsDone());
		CHECK_FALSE(preparation.HasFailed());
		CHECK(preparation.GetProgress() == 1.0f);
	}

	TEST_CASE("What can't be prepared is told, and loading throws as without preparing")
	{
		const AssetLibrary library(GetContentFolder());
		JobSystem jobs(2);
		World world;

		const auto check = [&jobs](AssetPreparation preparation)
			{
				Finish(jobs, preparation);

				CHECK(preparation.HasFailed());
				CHECK_FALSE(preparation.GetError().empty());
			};

		const std::string missing = "Assets/Models/Missing/missing.gltf";
		const std::string damaged = (GetContentFolder() / "damaged.gltf").generic_string();

		for (const std::string& path : { missing, damaged })
		{
			check(AssetPreparation::PrepareModel(jobs, world.GetContext(), path));
			CHECK_THROWS(world.scene.AddModelFromFile(path.c_str(), 1.0f));
		}

		check(AssetPreparation::PrepareScene(jobs, world.GetContext(&library), "Assets/Scenes/cut.scene"));
		CHECK_THROWS(SceneFile::LoadAsset(world.scene, "Assets/Scenes/cut.scene", world.GetContext(&library)));

		check(AssetPreparation::PrepareScene(jobs, world.GetContext(&library), "Assets/Scenes/none.scene"));
		CHECK_THROWS(SceneFile::LoadAsset(world.scene, "Assets/Scenes/none.scene", world.GetContext(&library)));

		check(AssetPreparation::PreparePrefab(jobs, world.GetContext(&library), "Assets/Prefabs/none.prefab"));
		CHECK_THROWS(Prefab::GetShared("Assets/Prefabs/none.prefab", &library));

		// without what the scene needs
		SceneLoadContext context;
		context.assets = &library;

		check(AssetPreparation::PrepareScene(jobs, context, AssetId(sceneId)));
		CHECK_THROWS(SceneFile::LoadAsset(world.scene, AssetId(sceneId), context));

		CHECK(world.scene.GetRegistry().Count<AudioSourceComponent>() == 0);
	}

	TEST_CASE("Handles can be dropped at any time")
	{
		const AssetLibrary library(GetContentFolder());
		const Loaded expected = LoadScene(library);

		JobSystem jobs(4);
		World world;

		for (int steps = 0; steps < 24; steps++)
		{
			{
				const AssetPreparation scene = AssetPreparation::PrepareScene(jobs, world.GetContext(&library), AssetId(sceneId));
				const AssetPreparation model = AssetPreparation::PrepareModel(jobs, world.GetContext(), fox, 0.01f);

				for (int i = 0; i < steps; i++)
				{
					jobs.UpdateMainThread(0.0f);
					std::this_thread::sleep_for(std::chrono::microseconds(100 * (steps % 5)));
				}
			}

			jobs.UpdateMainThread(0.002f);
		}

		CheckSame(LoadScene(library), expected);
		CheckSame(LoadScene(library, &jobs), expected);
	}

	TEST_CASE("The job system can be destroyed while preparing")
	{
		const AssetLibrary library(GetContentFolder());
		const Loaded expected = LoadScene(library);

		World world;

		for (int steps = 0; steps < 24; steps++)
		{
			auto jobs = std::make_unique<JobSystem>(1 + steps % 4);

			const AssetPreparation scene = AssetPreparation::PrepareScene(*jobs, world.GetContext(&library), AssetId(sceneId));
			const AssetPreparation model = AssetPreparation::PrepareModel(*jobs, world.GetContext(), fox, 0.01f);

			for (int i = 0; i < steps; i++)
			{
				jobs->UpdateMainThread(0.0f);
				std::this_thread::sleep_for(std::chrono::microseconds(100 * (steps % 5)));
			}

			jobs.reset();

			// what was not finished never will be, which has to be told
			for (const AssetPreparation& preparation : { scene, model })
			{
				CHECK(preparation.IsDone());

				if (preparation.HasFailed())
					CHECK_FALSE(preparation.GetError().empty());
			}
		}

		CheckSame(LoadScene(library), expected);
	}
}
