// loading and unloading of the regions of a world, without a GPU
#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Assets/DataFile.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"
#include "Scene/WorldStreaming.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <thread>

namespace
{
	constexpr float regionSize = 10.0f;
	constexpr int regionsPerSide = 8; // from -4 to 3 on both axes
	constexpr int firstRegion = -4;

	constexpr std::uint64_t damagedScene = 0x99u;

	std::uint64_t GetSceneId(int x, int z)
	{
		return 0x1000u + static_cast<std::uint64_t>((x - firstRegion) * regionsPerSide + (z - firstRegion));
	}

	Entity AddBody(Scene& scene, PhysicsWorld& physics, const std::string& name, DirectX::XMFLOAT3 position)
	{
		const Entity entity = scene.CreateEntity(name);
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });
		description.motionType = PhysicsMotionType::Static;

		scene.AddPhysicsBody(entity, physics, description);

		return entity;
	}

	// "box" with a body, a child "lid" and a material of its own, "tree" with a material which all regions have.
	// The region at 0, 0 has a camera, a directional light and other settings too
	std::vector<std::byte> MakeRegionScene(int x, int z)
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		Scene scene;

		const DirectX::XMFLOAT3 center = { (static_cast<float>(x) + 0.5f) * regionSize, 0.0f, (static_cast<float>(z) + 0.5f) * regionSize };
		const std::string own = std::format("ground {} {}", x, z);

		scene.AddMaterialData(own, Material::DescribeColored({ 1.0f, 0.0f, 0.0f }, 0.5f, 0.0f));
		scene.AddMaterialData("bark", Material::DescribeColored({ 0.5f, 0.2f, 0.0f }, 0.9f, 0.0f));

		const Entity box = AddBody(scene, *physics, "box", center);
		const Entity lid = scene.CreateEntity("lid");
		scene.SetParent(lid, box);
		scene.GetRegistry().Add<MaterialComponent>(box).materials = { own };

		const Entity tree = AddBody(scene, *physics, "tree", { center.x + 1.0f, 0.0f, center.z });
		scene.GetRegistry().Add<MaterialComponent>(tree).materials = { "bark" };

		if (x == 0 && z == 0)
		{
			const Entity camera = scene.CreateEntity("camera of the region");
			scene.GetRegistry().Add<CameraComponent>(camera);
			scene.SetActiveCamera(camera);

			scene.GetRegistry().Add<DirectionalLightComponent>(scene.CreateEntity("sun of the region"));
			scene.SetTimeScale(0.25f);
			scene.GetEnvironment().ambientSky.x = 0.5f;
		}

		scene.UpdateHeadless();

		const SceneSaveResult result = SceneFile::Save(scene);
		REQUIRE(result.issues.empty());

		return result.data;
	}

	// a folder with the scenes of all regions and a damaged one, made once
	struct Content
	{
		std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_streaming";

		Content()
		{
			std::filesystem::create_directories(path);

			std::vector<AssetInfo> infos;

			const auto add = [&](std::uint64_t id, const std::string& name, std::span<const std::byte> data)
				{
					AssetInfo info;
					info.id = AssetId(id);
					info.type = AssetType::Scene;
					info.path = name;
					info.fileName = info.id.ToString();

					AssetFile::Write(path / info.fileName, info.type, SceneFile::version, data);
					infos.push_back(std::move(info));
				};

			for (int x = firstRegion; x < firstRegion + regionsPerSide; x++)
				for (int z = firstRegion; z < firstRegion + regionsPerSide; z++)
					add(GetSceneId(x, z), std::format("Assets/Scenes/region_{}_{}.scene", x, z), MakeRegionScene(x, z));

			const std::vector<std::byte> whole = MakeRegionScene(1, 1);
			add(damagedScene, "Assets/Scenes/damaged.scene", std::span(whole).first(whole.size() / 2));

			AssetIndex::Save(path, infos);
		}

		Content(const Content&) = delete;
		Content& operator=(const Content&) = delete;

		~Content()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};

	const AssetLibrary& GetLibrary()
	{
		static const Content content;
		static const AssetLibrary library(content.path);

		return library;
	}

	WorldDescription MakeDescription()
	{
		WorldDescription description;
		description.regionSize = regionSize;

		for (int x = firstRegion; x < firstRegion + regionsPerSide; x++)
			for (int z = firstRegion; z < firstRegion + regionsPerSide; z++)
				description.regions.push_back({ x, z, { GetSceneId(x, z) } });

		return description;
	}

	DirectX::XMFLOAT3 Center(int x, int z)
	{
		return { (static_cast<float>(x) + 0.5f) * regionSize, 0.0f, (static_cast<float>(z) + 0.5f) * regionSize };
	}

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		Scene scene;
		JobSystem jobs{ 4 };

		World() = default;
		World(const World&) = delete;
		World& operator=(const World&) = delete;

		SceneLoadContext GetContext() const
		{
			SceneLoadContext context;
			context.physics = physics.get();
			context.assets = &GetLibrary();

			return context;
		}

		std::unique_ptr<WorldStreaming> Stream(const WorldStreamingOptions& options, const WorldDescription& description = MakeDescription())
		{
			return std::make_unique<WorldStreaming>(description, jobs, scene, GetContext(), options);
		}

		void Frame(WorldStreaming& streaming)
		{
			streaming.Update();
			scene.UpdateHeadless();
			jobs.UpdateMainThread(0.002f);
		}

		// frames until nothing is left to do
		void Settle(WorldStreaming& streaming)
		{
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);

			for (int quiet = 0; quiet < 3;)
			{
				const WorldStreamingCounts before = streaming.GetCounts();

				Frame(streaming);

				const WorldStreamingCounts after = streaming.GetCounts();
				quiet = after.preparing == 0 && before.loaded == after.loaded && before.failed == after.failed ? quiet + 1 : 0;

				REQUIRE(std::chrono::steady_clock::now() < end);

				// jobs need time, which a sleep gives them
				if (after.preparing != 0)
					std::this_thread::sleep_for(std::chrono::microseconds(200));
			}
		}

		size_t Entities() const
		{
			return scene.GetRegistry().GetEntityCount();
		}

		size_t Bodies() const
		{
			return scene.GetRegistry().Count<PhysicsComponent>();
		}
	};

	void SetPoint(WorldStreaming& streaming, DirectX::XMFLOAT3 point)
	{
		streaming.SetPoints(std::span(&point, 1));
	}

	Entity FindIn(const Scene& scene, std::span<const Entity> entities, const std::string& name)
	{
		for (const Entity entity : entities)
			if (scene.IsAlive(entity) && scene.GetDisplayName(entity).starts_with(name))
				return entity;

		return {};
	}

	// only the region under the point
	const WorldStreamingOptions onlyOne = { 0.0f, 2.0f, 2 };
}

TEST_SUITE("WorldStreaming")
{
	TEST_CASE("A description is saved and read")
	{
		WorldDescription description = MakeDescription();
		description.origin = { -3.0f, 7.5f };

		const std::vector<std::byte> data = DataFile::Write(description);
		const WorldDescription read = DataFile::Read<WorldDescription>(data);

		CHECK(read.regionSize == regionSize);
		CHECK(read.origin.x == -3.0f);
		CHECK(read.origin.y == 7.5f);
		REQUIRE(read.regions.size() == description.regions.size());

		for (size_t i = 0; i < read.regions.size(); i++)
		{
			CHECK(read.regions[i].x == description.regions[i].x);
			CHECK(read.regions[i].z == description.regions[i].z);
			CHECK((read.regions[i].scene == description.regions[i].scene));
		}

		CHECK_NOTHROW(CheckWorldDescription(read));
		CHECK_THROWS(DataFile::Read<WorldDescription>(std::span(data).first(data.size() / 2)));
	}

	TEST_CASE("Descriptions and options which can't be used are refused")
	{
		World world;

		const auto refused = [&world](const WorldDescription& description, const WorldStreamingOptions& options = {})
			{
				CHECK_THROWS(WorldStreaming(description, world.jobs, world.scene, world.GetContext(), options));
			};

		WorldDescription twice = MakeDescription();
		twice.regions.push_back(twice.regions.front());
		refused(twice);

		for (const float size : { 0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
		{
			WorldDescription description = MakeDescription();
			description.regionSize = size;
			refused(description);
		}

		WorldDescription noScene = MakeDescription();
		noScene.regions.front().scene = {};
		refused(noScene);

		WorldDescription noOrigin = MakeDescription();
		noOrigin.origin.x = std::numeric_limits<float>::infinity();
		refused(noOrigin);

		refused(MakeDescription(), { 10.0f, 10.0f, 2 });
		refused(MakeDescription(), { -1.0f, 10.0f, 2 });
		refused(MakeDescription(), { 10.0f, 20.0f, 0 });
	}

	TEST_CASE("Positions belong to the squares of the grid")
	{
		World world;
		WorldDescription description = MakeDescription();
		description.origin = { 5.0f, -5.0f };

		const auto streaming = world.Stream({}, description);

		CHECK((streaming->GetCoordinates({ 5.0f, 100.0f, -5.0f }) == WorldRegionCoordinates{ 0, 0 }));
		CHECK((streaming->GetCoordinates({ 4.9f, 0.0f, 4.9f }) == WorldRegionCoordinates{ -1, 0 }));
		CHECK((streaming->GetCoordinates({ -15.1f, 0.0f, -25.1f }) == WorldRegionCoordinates{ -3, -3 }));
		CHECK(streaming->HasRegion({ -4, 3 }));
		CHECK_FALSE(streaming->HasRegion({ 4, 0 }));
		CHECK((streaming->GetState({ 40, 40 }) == WorldRegionState::Unloaded));
	}

	TEST_CASE("Regions are loaded nearest first")
	{
		World world;
		const auto streaming = world.Stream({ 18.0f, 30.0f, 1 });

		const DirectX::XMFLOAT3 point = { 3.0f, 0.0f, 2.0f };
		std::vector<float> distances;

		streaming->SetLoadedCallback([&](WorldRegionCoordinates region, std::span<const Entity>, std::span<const std::string> issues)
			{
				CHECK(issues.empty());

				const float minX = static_cast<float>(region.x) * regionSize;
				const float minZ = static_cast<float>(region.z) * regionSize;
				const float x = (std::max)({ minX - point.x, 0.0f, point.x - minX - regionSize });
				const float z = (std::max)({ minZ - point.z, 0.0f, point.z - minZ - regionSize });

				distances.push_back(std::hypot(x, z));
			});

		SetPoint(*streaming, point);
		CHECK(streaming->GetProgress() == 0.0f);

		world.Settle(*streaming);

		CHECK(distances.size() > 8);
		CHECK(std::ranges::is_sorted(distances));
		CHECK(distances.back() <= 18.0f);
		CHECK(streaming->GetCounts().loaded == distances.size());
		CHECK(streaming->GetProgress() == 1.0f);
	}

	TEST_CASE("One region is created or unloaded in a frame")
	{
		World world;
		const auto streaming = world.Stream({ 5.0f, 8.0f, 3 });

		SetPoint(*streaming, Center(-2, 0));
		world.Settle(*streaming);

		SetPoint(*streaming, Center(2, 0));

		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
		size_t changes = 0;

		while (streaming->GetCounts().preparing != 0 || changes == 0 || streaming->GetState({ -2, 0 }) != WorldRegionState::Unloaded
			|| streaming->GetState({ -1, 0 }) != WorldRegionState::Unloaded)
		{
			const size_t before = streaming->GetCounts().loaded;
			world.Frame(*streaming);
			const size_t after = streaming->GetCounts().loaded;

			CHECK((after > before ? after - before : before - after) <= 1);
			changes += after != before;

			REQUIRE(std::chrono::steady_clock::now() < end);
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}
	}

	TEST_CASE("Between the radii nothing changes")
	{
		World world;
		const auto streaming = world.Stream({ 4.0f, 12.0f, 2 });

		size_t loads = 0;
		size_t unloads = 0;
		streaming->SetLoadedCallback([&](WorldRegionCoordinates, std::span<const Entity>, std::span<const std::string>) { loads++; });
		streaming->SetUnloadCallback([&](WorldRegionCoordinates, std::span<const Entity>) { unloads++; });

		SetPoint(*streaming, { 5.0f, 0.0f, 5.0f });
		world.Settle(*streaming);

		// the region at 1, 0 starts at x = 10
		CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Unloaded));

		SetPoint(*streaming, { 7.0f, 0.0f, 5.0f });
		world.Settle(*streaming);
		CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Loaded));

		const size_t loadsThen = loads;
		const size_t unloadsThen = unloads;

		for (int i = 0; i < 20; i++)
		{
			SetPoint(*streaming, { i % 2 == 0 ? 5.0f : 7.0f, 0.0f, 5.0f });
			world.Settle(*streaming);
			CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Loaded));
		}

		CHECK(loads == loadsThen);
		CHECK(unloads == unloadsThen);
	}

	TEST_CASE("Several points keep their regions")
	{
		World world;
		const auto streaming = world.Stream(onlyOne);

		std::vector<DirectX::XMFLOAT3> points = { Center(-4, -4), Center(3, 3), Center(3, 3) };
		streaming->SetPoints(points);
		world.Settle(*streaming);

		CHECK(streaming->GetCounts().loaded == 2);
		CHECK((streaming->GetState({ -4, -4 }) == WorldRegionState::Loaded));
		CHECK((streaming->GetState({ 3, 3 }) == WorldRegionState::Loaded));
		CHECK(world.Bodies() == 4);

		points.erase(points.begin());
		streaming->SetPoints(points);
		world.Settle(*streaming);

		CHECK(streaming->GetCounts().loaded == 1);
		CHECK((streaming->GetState({ -4, -4 }) == WorldRegionState::Unloaded));

		streaming->SetPoints({});
		world.Settle(*streaming);

		CHECK(streaming->GetCounts().loaded == 0);
		CHECK(world.Entities() == 0);
		CHECK(world.scene.GetMaterialData().empty());
	}

	TEST_CASE("A point which jumps away while regions are prepared")
	{
		World world;
		const auto streaming = world.Stream({ 5.0f, 8.0f, 3 });

		SetPoint(*streaming, Center(-3, -3));
		streaming->Update();
		CHECK(streaming->GetCounts().preparing == 3);

		SetPoint(*streaming, Center(2, 2));
		world.Settle(*streaming);

		CHECK(streaming->GetCounts().loaded == 5);
		CHECK((streaming->GetState({ 2, 2 }) == WorldRegionState::Loaded));
		CHECK((streaming->GetState({ -3, -3 }) == WorldRegionState::Unloaded));
		CHECK(world.Bodies() == 10);
	}

	TEST_CASE("Callbacks get valid entities, and released ones stay")
	{
		World world;
		const auto streaming = world.Stream(onlyOne);

		Entity car;
		size_t unloads = 0;

		streaming->SetLoadedCallback([&](WorldRegionCoordinates region, std::span<const Entity> entities, std::span<const std::string>)
			{
				CHECK((region == WorldRegionCoordinates{ 1, 1 }));
				CHECK(entities.size() == 3);
				CHECK(std::ranges::all_of(entities, [&](Entity entity) { return world.scene.IsAlive(entity); }));
			});
		streaming->SetUnloadCallback([&](WorldRegionCoordinates, std::span<const Entity> entities)
			{
				unloads++;
				CHECK_FALSE(entities.empty());
				CHECK(std::ranges::all_of(entities, [&](Entity entity) { return world.scene.IsAlive(entity); }));
				CHECK_THROWS(streaming->Update());

				// released as late as this
				CHECK(streaming->Release(car));
			});

		SetPoint(*streaming, Center(1, 1));
		world.Settle(*streaming);

		car = FindIn(world.scene, streaming->GetEntities({ 1, 1 }), "box");
		REQUIRE_FALSE(car.IsNull());

		const Entity lid = world.scene.GetRegistry().Get<HierarchyComponent>(car).children.front();
		CHECK_THROWS(streaming->Release(lid));

		streaming->SetPoints({});
		world.Settle(*streaming);

		CHECK(unloads == 1);
		CHECK(world.scene.IsAlive(car));
		CHECK(world.scene.IsAlive(lid));
		CHECK(world.Entities() == 2);
		CHECK(world.Bodies() == 1);
		CHECK(world.scene.GetMaterialData().size() == 1); // of the car, which still uses it
		CHECK_FALSE(streaming->Release(car));
	}

	TEST_CASE("Destroyed and reparented entities")
	{
		World world;
		const auto streaming = world.Stream(onlyOne);

		const Entity hand = world.scene.CreateEntity("hand");

		SetPoint(*streaming, Center(1, 1));
		world.Settle(*streaming);

		std::vector<Entity> entities = streaming->GetEntities({ 1, 1 });
		const Entity box = FindIn(world.scene, entities, "box");
		const Entity lid = FindIn(world.scene, entities, "lid");
		const Entity tree = FindIn(world.scene, entities, "tree");

		// the lid is picked up, the tree destroyed, and something of the game put on the box
		world.scene.SetParent(lid, hand);
		world.scene.DestroyEntity(tree);
		const Entity sticker = world.scene.CreateEntity("sticker");
		world.scene.SetParent(sticker, box);
		world.Frame(*streaming);

		CHECK(streaming->GetEntities({ 1, 1 }).size() == 2);
		CHECK(streaming->GetCounts().entities == 2);

		streaming->SetPoints({});
		world.Settle(*streaming);

		CHECK_FALSE(world.scene.IsAlive(box));
		CHECK_FALSE(world.scene.IsAlive(sticker));
		CHECK(world.scene.IsAlive(lid));
		CHECK(world.Entities() == 2);

		// the region comes back whole, and the lid stays with the game
		SetPoint(*streaming, Center(1, 1));
		world.Settle(*streaming);
		CHECK(world.Entities() == 5);
	}

	TEST_CASE("A region which can't be loaded fails once")
	{
		World world;
		WorldDescription description = MakeDescription();

		for (WorldRegionDescription& region : description.regions)
			if (region.x == 1 && region.z == 0)
				region.scene.id = damagedScene;
			else if (region.x == 2 && region.z == 0)
				region.scene.id = 0x12345u; // no such asset

		const auto streaming = world.Stream({ 15.0f, 25.0f, 2 }, description);

		SetPoint(*streaming, Center(1, 0));
		world.Settle(*streaming);

		CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Failed));
		CHECK((streaming->GetState({ 2, 0 }) == WorldRegionState::Failed));
		CHECK_FALSE(streaming->GetError({ 1, 0 }).empty());
		CHECK_FALSE(streaming->GetError({ 2, 0 }).empty());
		CHECK(streaming->GetCounts().failed == 2);
		CHECK((streaming->GetState({ 0, 0 }) == WorldRegionState::Loaded));
		CHECK(streaming->GetProgress() == 1.0f);

		const size_t entities = world.Entities();

		for (int i = 0; i < 10; i++)
		{
			world.Frame(*streaming);
			CHECK(streaming->GetCounts().preparing == 0);
		}

		CHECK(world.Entities() == entities);

		// out of the unload radius once, then it is tried again
		SetPoint(*streaming, Center(-4, -4));
		world.Settle(*streaming);
		CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Unloaded));
		CHECK(streaming->GetError({ 1, 0 }).empty());

		SetPoint(*streaming, Center(1, 0));
		world.Settle(*streaming);
		CHECK((streaming->GetState({ 1, 0 }) == WorldRegionState::Failed));
	}

	TEST_CASE("Regions don't change settings, ids or camera of the scene")
	{
		for (const bool isEmpty : { true, false })
		{
			CAPTURE(isEmpty);

			World world;
			Entity camera;

			if (!isEmpty)
			{
				camera = world.scene.CreateEntity("camera of the game");
				world.scene.GetRegistry().Add<CameraComponent>(camera);
				world.scene.SetActiveCamera(camera);
				world.scene.SetTimeScale(2.0f);
				world.scene.GetEnvironment().ambientSky.x = 0.125f;
			}

			const float timeScale = world.scene.GetTimeScale();
			const float ambient = world.scene.GetEnvironment().ambientSky.x;

			const auto streaming = world.Stream(onlyOne);
			SetPoint(*streaming, Center(0, 0));
			world.Settle(*streaming);

			CHECK(streaming->GetEntities({ 0, 0 }).size() == 5);
			CHECK(world.scene.GetTimeScale() == timeScale);
			CHECK(world.scene.GetEnvironment().ambientSky.x == ambient);
			CHECK((world.scene.GetActiveCamera() == camera));

			// ids go on from what the scene had, so loading twice gives new ones
			std::vector<std::uint64_t> ids;
			for (const Entity entity : streaming->GetEntities({ 0, 0 }))
				ids.push_back(world.scene.GetRegistry().Get<IdComponent>(entity).id);

			streaming->UnloadAll();
			world.Settle(*streaming);

			for (const Entity entity : streaming->GetEntities({ 0, 0 }))
				CHECK(world.scene.GetRegistry().Get<IdComponent>(entity).id > ids.back());
		}
	}

	TEST_CASE("Going back and forth doesn't let the scene grow")
	{
		World world;

		// of the game, which stays
		world.scene.AddMaterialData("mine", Material::DescribeColored({ 0.0f, 1.0f, 0.0f }, 0.5f, 0.0f));

		const auto streaming = world.Stream({ 12.0f, 14.0f, 2 });

		size_t entities = 0;
		size_t bodies = 0;
		size_t materials = 0;

		for (int i = 0; i < 20; i++)
		{
			CAPTURE(i);

			SetPoint(*streaming, Center(-2, 1));
			world.Settle(*streaming);

			if (i == 0)
			{
				entities = world.Entities();
				bodies = world.Bodies();
				materials = world.scene.GetMaterialData().size();
				CHECK(entities > 0);
				CHECK(materials > 2);
			}

			CHECK(world.Entities() == entities);
			CHECK(world.Bodies() == bodies);
			CHECK(world.scene.GetMaterialData().size() == materials);

			SetPoint(*streaming, Center(2, -2));
			world.Settle(*streaming);
		}

		streaming->UnloadAll();
		world.scene.UpdateHeadless();

		CHECK(world.Entities() == 0);
		CHECK(world.scene.GetMaterialData().size() == 1);
		CHECK(world.scene.GetMaterialData().contains("mine"));
	}

	TEST_CASE("Loading at once")
	{
		World world;
		const auto streaming = world.Stream({ 12.0f, 14.0f, 1 });

		SetPoint(*streaming, Center(-2, -2));
		streaming->LoadNow();

		const size_t loaded = streaming->GetCounts().loaded;
		CHECK(loaded == 9);
		CHECK(streaming->GetCounts().preparing == 0);
		CHECK(streaming->GetProgress() == 1.0f);

		// a teleport, with one preparation under way
		SetPoint(*streaming, Center(2, 2));
		streaming->Update();
		streaming->LoadNow();
		world.scene.UpdateHeadless();

		CHECK(streaming->GetCounts().loaded == 9);
		CHECK((streaming->GetState({ -2, -2 }) == WorldRegionState::Unloaded));
		CHECK((streaming->GetState({ 2, 2 }) == WorldRegionState::Loaded));
		CHECK(world.Bodies() == 18);
	}

	TEST_CASE("Destroying it keeps what is loaded and cancels the rest")
	{
		World world;

		for (int frames = 0; frames < 12; frames++)
		{
			auto streaming = world.Stream({ 12.0f, 14.0f, 4 });
			SetPoint(*streaming, Center(0, 0));

			for (int i = 0; i < frames; i++)
			{
				world.Frame(*streaming);
				std::this_thread::sleep_for(std::chrono::microseconds(100 * (frames % 4)));
			}

			const size_t entities = world.Entities();
			streaming.reset();

			for (int i = 0; i < 5; i++)
			{
				world.jobs.UpdateMainThread(0.002f);
				world.scene.UpdateHeadless();
			}

			CHECK(world.Entities() == entities);
			world.scene.RemoveAllEntities(nullptr);
		}
	}
}
