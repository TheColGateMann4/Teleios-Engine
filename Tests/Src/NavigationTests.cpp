// navigation meshes, queries, crowds and their link to scenes. None of it needs a GPU
#include "TestApplication.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Navigation/NavigationCrowd.h"
#include "Navigation/NavigationMesh.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Components/NavigationAgentComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/NavigationAreaComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/SceneFile.h"
#include "Scene/WorldStreaming.h"
#include "Scene/Systems/PhysicsSystem.h"
#include "Scene/Systems/NavigationSystem.h"
#include "System/JobSystem.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainEditing.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <process.h>
#include <thread>
#include <vector>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr XMFLOAT4 noRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	constexpr float step = 1.0f / 60.0f;

	NavigationSettings SmallTiles()
	{
		NavigationSettings settings;
		settings.tileSize = 16.0f;

		return settings;
	}

	XMFLOAT4 Turn(float x, float y, float z)
	{
		XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(x, y, z));

		return rotation;
	}

	NavigationSource Source(std::shared_ptr<const PhysicsShape> shape, XMFLOAT3 position, XMFLOAT4 rotation = noRotation)
	{
		NavigationSource source;
		source.shape = std::move(shape);
		source.pose = { position, rotation };

		return source;
	}

	NavigationSource Box(XMFLOAT3 center, XMFLOAT3 halfExtents, XMFLOAT4 rotation = noRotation)
	{
		return Source(std::make_shared<PhysicsBoxShape>(halfExtents), center, rotation);
	}

	// flat ground with its top at height 0, around the origin
	NavigationSource Ground(float halfSize)
	{
		return Box({ 0.0f, -0.5f, 0.0f }, { halfSize, 0.5f, halfSize });
	}

	// a mesh with ground of the size around the origin, built
	struct World
	{
		explicit World(float halfSize = 16.0f, const NavigationSettings& settings = SmallTiles(), JobSystem* jobs = nullptr)
			:
			mesh(settings, jobs)
		{
			mesh.AddBounds({ { -halfSize, -5.0f, -halfSize }, { halfSize, 5.0f, halfSize } });
		}

		NavigationPath Path(XMFLOAT3 from, XMFLOAT3 to, const NavigationFilter& filter = {})
		{
			corners.resize(256);
			const NavigationPath path = mesh.FindPath(from, to, corners, filter);
			corners.resize(path.cornerCount);

			return path;
		}

		bool IsWalkable(XMFLOAT3 point) const
		{
			return mesh.FindNearestPoint(point, { 0.1f, 0.5f, 0.1f }).has_value();
		}

		NavigationMesh mesh;
		std::vector<XMFLOAT3> corners;
	};

	float Distance(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return std::hypot(a.x - b.x, a.z - b.z);
	}

	// grid of heights of a function over size * size from the corner
	template<class Function>
	std::shared_ptr<PhysicsHeightFieldShape> Field(float size, std::uint32_t samples, const Function& height, std::vector<std::uint8_t> holes = {})
	{
		std::vector<std::uint16_t> heights;

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
			{
				const float cell = size / static_cast<float>(samples - 1);
				const float value = height(static_cast<float>(x) * cell, static_cast<float>(z) * cell);
				heights.push_back(static_cast<std::uint16_t>(std::lround((value + 10.0f) / 40.0f * 65535.0f)));
			}

		return std::make_shared<PhysicsHeightFieldShape>(samples, size, -10.0f, 40.0f, heights, holes);
	}

	// steps the crowd until every agent stands, returns the seconds which that took
	float Walk(NavigationMesh& mesh, NavigationCrowd& crowd, std::span<const NavigationCrowd::AgentId> agents, float limit,
		const std::function<void()>& check = {})
	{
		float time = 0.0f;

		while (time < limit)
		{
			mesh.Update();
			crowd.Update(step);
			time += step;

			if (check)
				check();

			const bool isDone = std::all_of(agents.begin(), agents.end(), [&](NavigationCrowd::AgentId agent)
				{
					const NavigationAgentState state = crowd.GetAgent(agent).state;
					return state == NavigationAgentState::Arrived || state == NavigationAgentState::Unreachable;
				});

			if (isDone)
				break;
		}

		return time;
	}

	// an entity which draws the tile and is its ground
	Entity AddTerrain(Scene& scene, PhysicsWorld& physics, TerrainTileData tile, XMFLOAT3 position)
	{
		const std::shared_ptr<const TerrainTileData> shared = std::make_shared<const TerrainTileData>(std::move(tile));

		const Entity entity = scene.CreateEntity("terrain");
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

		PhysicsBodyDescription description;
		description.shape = TerrainAssets::GetSharedShape(shared);
		description.motionType = PhysicsMotionType::Static;

		scene.AddPhysicsBody(entity, physics, description);
		scene.AddTerrain(entity, shared);

		return entity;
	}

	template<class Function>
	TerrainTileData MakeTile(float size, std::uint32_t samples, const Function& height)
	{
		TerrainTileData tile = TerrainTileData::Create(size, samples, -10.0f, 40.0f, { TerrainLayer{ "Ground" } }, 16);

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
				tile.SetSampleHeight(x, z, height(static_cast<float>(x) * tile.GetCellSize(), static_cast<float>(z) * tile.GetCellSize()));

		return tile;
	}

	// steps until no tile waits for a build. Changed terrain reaches its collider with the next fixed step, which not
	// every step of the application has
	void BuildBySteps(TestApplication& application, const NavigationMesh& mesh)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);

		for (int steps = 0; steps < 3 || mesh.GetStatistics().pending != 0; steps++)
		{
			application.Step(step);
			std::this_thread::sleep_for(std::chrono::microseconds(200));

			REQUIRE(std::chrono::steady_clock::now() < end);
		}
	}

	// regions in a row along X, each a square of terrain with the same ground at their borders
	constexpr float regionSize = 32.0f;
	constexpr int regionCount = 4;

	float GetRegionHeight(float x, float z)
	{
		return 0.4f * std::sin(0.3f * x) + 0.4f * std::cos(0.25f * z);
	}

	// a library with a scene for each region
	struct RegionContent
	{
		// both configurations may be tested at the same time
		std::filesystem::path path = std::filesystem::temp_directory_path() / ("teleios_navigation_regions" + std::to_string(_getpid()));
		WorldDescription description;

		RegionContent()
		{
			std::filesystem::create_directories(path);
			description.regionSize = regionSize;

			std::vector<AssetInfo> infos;

			for (int x = 0; x < regionCount; x++)
			{
				std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
				Scene scene;

				const float corner = static_cast<float>(x) * regionSize;
				AddTerrain(scene, *physics, MakeTile(regionSize, 33, [&](float localX, float z) { return GetRegionHeight(corner + localX, z); }),
					{ corner, 0.0f, 0.0f });
				scene.UpdateHeadless();

				const SceneSaveResult saved = SceneFile::Save(scene);
				REQUIRE(saved.issues.empty());

				AssetInfo info;
				info.id = AssetId(0x100u + static_cast<std::uint64_t>(x));
				info.type = AssetType::Scene;
				info.path = "Assets/Scenes/region" + std::to_string(x) + ".scene";
				info.fileName = info.id.ToString();

				AssetFile::Write(path / info.fileName, info.type, SceneFile::version, saved.data);
				description.regions.push_back({ x, 0, { 0x100u + static_cast<std::uint64_t>(x) } });
				infos.push_back(std::move(info));
			}

			AssetIndex::Save(path, infos);
		}

		RegionContent(const RegionContent&) = delete;

		~RegionContent()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};
}

TEST_SUITE("Navigation")
{
	TEST_CASE("settings which can't be used throw")
	{
		NavigationSettings settings;
		settings.tileSize = 10.1f;
		CHECK_THROWS(NavigationMesh{ settings });

		settings = {};
		settings.agentRadius = 0.0f;
		CHECK_THROWS(NavigationMesh{ settings });

		settings = {};
		settings.maxTiles = 100000;
		CHECK_THROWS(NavigationMesh{ settings });
	}

	TEST_CASE("every shape blocks the way and is solid")
	{
		const std::vector<XMFLOAT3> hull = { { -2, -1, -2 }, { 2, -1, -2 }, { 2, -1, 2 }, { -2, -1, 2 }, { -1, 2, -1 }, { 1, 2, -1 }, { 1, 2, 1 }, { -1, 2, 1 } };

		std::vector<PhysicsCompoundPart> parts(2);
		parts[0].shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 1.0f, 1.0f, 2.0f });
		parts[0].position = { -1.0f, 0.0f, 0.0f };
		parts[1].shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 1.0f, 1.0f, 2.0f });
		parts[1].position = { 1.0f, 0.0f, 0.0f };

		const std::pair<const char*, std::shared_ptr<const PhysicsShape>> shapes[] =
		{
			{ "box", std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 2.0f, 2.0f, 2.0f }) },
			{ "sphere", std::make_shared<PhysicsSphereShape>(2.5f) },
			{ "capsule", std::make_shared<PhysicsCapsuleShape>(2.0f, 6.0f) },
			{ "pyramid", std::make_shared<PhysicsPyramidShape>(XMFLOAT3{ 2.5f, 2.0f, 2.5f }) },
			{ "convex", std::make_shared<PhysicsConvexShape>(hull) },
			{ "compound", std::make_shared<PhysicsCompoundShape>(parts) }
		};

		for (const auto& [name, shape] : shapes)
		{
			const std::string shapeName = name;
			CAPTURE(shapeName);

			World world;
			world.mesh.SetSource(1, Ground(16.0f));
			world.mesh.SetSource(2, Source(shape, { 0.0f, 1.0f, 0.0f }));
			world.mesh.BuildAll();

			const NavigationPath path = world.Path({ -8.0f, 0.0f, 0.0f }, { 8.0f, 0.0f, 0.0f });

			CHECK(path.status == NavigationPathStatus::Complete);
			CHECK(path.length > 16.3f);
			CHECK(path.length < 24.0f);
			CHECK_FALSE(world.IsWalkable({ 0.0f, 0.0f, 0.0f }));
			CHECK(world.mesh.GetError().empty());
		}
	}

	TEST_CASE("a thin wall of a mesh blocks from both sides")
	{
		// one-sided triangles of a wall along Z
		const std::vector<XMFLOAT3> vertices = { { 0, 0, -5 }, { 0, 3, -5 }, { 0, 3, 5 }, { 0, 0, 5 } };
		const std::vector<std::uint32_t> indices = { 0, 1, 2, 0, 2, 3 };

		World world;
		world.mesh.SetSource(1, Ground(16.0f));
		world.mesh.SetSource(2, Source(std::make_shared<PhysicsMeshShape>(vertices, indices), { 0.05f, 0.0f, 0.0f }));
		world.mesh.BuildAll();

		CHECK(world.Path({ -4.0f, 0.0f, 0.0f }, { 4.0f, 0.0f, 0.0f }).length > 12.0f);
		CHECK(world.Path({ 4.0f, 0.0f, 0.0f }, { -4.0f, 0.0f, 0.0f }).length > 12.0f);

		const std::optional<NavigationRayHit> hit = world.mesh.Raycast({ -4.0f, 0.0f, 0.0f }, { 4.0f, 0.0f, 0.0f });
		REQUIRE(hit);
		CHECK(hit->isBlocked);
		CHECK(hit->position.x < 0.0f);
		CHECK(hit->position.x > -1.0f);
	}

	TEST_CASE("terrain is walked on, its holes are not")
	{
		constexpr std::uint32_t samples = 33;
		constexpr std::uint32_t cells = samples - 1;

		const auto height = [](float x, float) { return 0.1f * x; };

		// a hole of 8 by 20 metres in the middle, cells of 1 metre
		std::vector<std::uint8_t> holes((cells * cells + 7) / 8, 0);

		for (std::uint32_t z = 6; z < 26; z++)
			for (std::uint32_t x = 12; x < 20; x++)
				holes[(z * cells + x) / 8] |= static_cast<std::uint8_t>(1u << ((z * cells + x) % 8));

		World world;
		world.mesh.SetSource(1, Source(Field(32.0f, samples, height, holes), { -16.0f, 0.0f, -16.0f }));
		world.mesh.BuildAll();

		const auto point = world.mesh.FindNearestPoint({ -10.0f, 0.6f, 3.0f });
		REQUIRE(point);
		CHECK(point->y == doctest::Approx(0.6f).epsilon(0.5));

		CHECK_FALSE(world.mesh.FindNearestPoint({ 0.0f, 1.6f, 0.0f }, { 1.0f, 3.0f, 1.0f }));

		const NavigationPath path = world.Path({ -10.0f, 0.6f, 0.0f }, { 10.0f, 2.6f, 0.0f });
		CHECK(path.status == NavigationPathStatus::Complete);
		CHECK(path.length > 27.0f);

		for (const XMFLOAT3& corner : world.corners)
			CHECK_FALSE((std::fabs(corner.x) < 3.9f && std::fabs(corner.z) < 9.9f));
	}

	TEST_CASE("slopes and steps")
	{
		for (const auto& [angle, isWalkable] : { std::pair{ 30.0f, true }, std::pair{ 60.0f, false } })
		{
			CAPTURE(angle);

			const float radians = DirectX::XMConvertToRadians(angle);

			World world;
			world.mesh.SetSource(1, Ground(16.0f));
			// a ramp which rises towards +X from the ground at x = 0, with a platform at its end
			world.mesh.SetSource(2, Box({ 4.0f * std::cos(radians) + 0.25f * std::sin(radians), 4.0f * std::sin(radians) - 0.25f * std::cos(radians), 0.0f },
				{ 4.0f, 0.25f, 3.0f }, Turn(0.0f, 0.0f, radians)));

			const float top = 8.0f * std::sin(radians);
			world.mesh.SetSource(3, Box({ 8.0f * std::cos(radians) + 2.0f, top - 0.5f, 0.0f }, { 2.0f, 0.5f, 3.0f }));
			world.mesh.BuildAll();

			const NavigationPath path = world.Path({ -6.0f, 0.0f, 0.0f }, { 8.0f * std::cos(radians) + 2.0f, top, 0.0f });
			CHECK((path.status == NavigationPathStatus::Complete) == isWalkable);
		}

		for (const auto& [height, isWalkable] : { std::pair{ 0.3f, true }, std::pair{ 0.8f, false } })
		{
			CAPTURE(height);

			World world;
			world.mesh.SetSource(1, Ground(16.0f));
			world.mesh.SetSource(2, Box({ 6.0f, height * 0.5f, 0.0f }, { 3.0f, height * 0.5f, 3.0f }));
			world.mesh.BuildAll();

			const NavigationPath path = world.Path({ -6.0f, 0.0f, 0.0f }, { 6.0f, height, 0.0f });
			CHECK((path.status == NavigationPathStatus::Complete) == isWalkable);
		}
	}

	TEST_CASE("areas cost and can be kept out of")
	{
		World world;
		world.mesh.SetSource(1, Ground(16.0f));

		// water along Z, which leaves a way around at the far end
		NavigationVolume water;
		water.center = { 0.0f, 0.0f, -3.0f };
		water.halfExtents = { 2.0f, 1.0f, 13.0f };
		water.area = NavigationAreas::water;
		world.mesh.SetVolume(2, water);
		world.mesh.BuildAll();

		const XMFLOAT3 from = { -8.0f, 0.0f, 0.0f };
		const XMFLOAT3 to = { 8.0f, 0.0f, 0.0f };

		// wading is cheaper than the long way with the default costs
		CHECK(world.Path(from, to).length == doctest::Approx(16.0f).epsilon(0.02));

		NavigationFilter expensive;
		expensive.costs[NavigationAreas::water] = 20.0f;
		CHECK(world.Path(from, to, expensive).length > 25.0f);

		NavigationFilter keptOut;
		keptOut.excluded = 1u << NavigationAreas::water;
		const NavigationPath around = world.Path(from, to, keptOut);
		CHECK(around.status == NavigationPathStatus::Complete);
		CHECK(around.length > 25.0f);
		CHECK_FALSE(world.mesh.FindNearestPoint({ 0.0f, 0.0f, 0.0f }, { 0.5f, 1.0f, 0.5f }, keptOut));

		water.area = NavigationAreas::forbidden;
		world.mesh.SetVolume(2, water);
		world.mesh.BuildAll();

		CHECK_FALSE(world.IsWalkable({ 0.0f, 0.0f, 0.0f }));
		CHECK(world.Path(from, to).length > 25.0f);

		world.mesh.RemoveVolume(2);
		world.mesh.BuildAll();
		CHECK(world.Path(from, to).length == doctest::Approx(16.0f).epsilon(0.02));
	}

	TEST_CASE("queries over many tiles")
	{
		World world(64.0f);
		world.mesh.SetSource(1, Ground(64.0f));
		world.mesh.SetSource(2, Box({ 0.0f, 1.0f, -10.0f }, { 1.0f, 2.0f, 54.0f }));
		world.mesh.BuildAll();

		CHECK(world.mesh.GetStatistics().tiles == 64);

		const NavigationPath path = world.Path({ -50.0f, 0.0f, -50.0f }, { 50.0f, 0.0f, -50.0f });
		CHECK(path.status == NavigationPathStatus::Complete);
		// around the end of the wall at z = 44
		CHECK(path.length > 200.0f);
		CHECK(path.length < 225.0f);
		CHECK(world.mesh.GetDistance({ -50.0f, 0.0f, -50.0f }, { 50.0f, 0.0f, -50.0f }).value_or(0.0f) == doctest::Approx(path.length));

		// a buffer which is too small
		XMFLOAT3 two[2];
		const NavigationPath cut = world.mesh.FindPath({ -50.0f, 0.0f, -50.0f }, { 50.0f, 0.0f, -50.0f }, two);
		CHECK(cut.cornerCount == 2);
		CHECK(cut.isTruncated);
		CHECK(cut.length == doctest::Approx(path.length));

		// the top of the wall is an island
		const NavigationPath partial = world.Path({ -50.0f, 0.0f, 0.0f }, { 0.0f, 3.0f, 0.0f });
		CHECK(partial.status == NavigationPathStatus::Partial);

		CHECK(world.Path({ 0.0f, 50.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }).status == NavigationPathStatus::NoStart);
		CHECK(world.Path({ -50.0f, 0.0f, 0.0f }, { 0.0f, 50.0f, 0.0f }).status == NavigationPathStatus::NoEnd);

		std::uint32_t state = 7;
		std::uint32_t same = 7;

		for (int i = 0; i < 50; i++)
		{
			const auto point = world.mesh.FindRandomPoint({ -20.0f, 0.0f, 5.0f }, 10.0f, state);
			REQUIRE(point);
			CHECK(Distance(*point, { -20.0f, 0.0f, 5.0f }) <= 10.0f);

			const auto again = world.mesh.FindRandomPoint({ -20.0f, 0.0f, 5.0f }, 10.0f, same);
			CHECK(again->x == point->x);
		}
	}

	TEST_CASE("queries run in jobs while tiles are replaced")
	{
		JobSystem jobs(4);
		World world(48.0f, SmallTiles(), &jobs);
		world.mesh.SetSource(1, Ground(48.0f));
		world.mesh.BuildAll();

		std::vector<Job<bool>> queries;

		for (int i = 0; i < 40; i++)
		{
			world.mesh.SetSource(2, Box({ 0.0f, 1.0f, static_cast<float>(i % 7) }, { 1.0f, 1.0f, 8.0f }));
			world.mesh.Update();

			queries.push_back(jobs.Run([&world]()
				{
					XMFLOAT3 corners[64];
					return world.mesh.FindPath({ -40.0f, 0.0f, 0.0f }, { 40.0f, 0.0f, 0.0f }, corners).IsFound();
				}));
		}

		for (const Job<bool>& query : queries)
			CHECK(query.Get());

		world.mesh.BuildAll();
		CHECK(world.mesh.GetStatistics().pending == 0);
	}

	TEST_CASE("an obstacle appears and goes")
	{
		World world;
		world.mesh.SetSource(1, Ground(16.0f));
		world.mesh.BuildAll();

		const XMFLOAT3 from = { -8.0f, 0.0f, 0.0f };
		const XMFLOAT3 to = { 8.0f, 0.0f, 0.0f };
		const float before = world.Path(from, to).length;

		NavigationSource door = Box({ 0.0f, 1.0f, 0.0f }, { 0.3f, 1.0f, 6.0f });
		door.isObstacle = true;

		const std::uint64_t revision = world.mesh.GetRevision();
		world.mesh.SetSource(2, door);
		CHECK(world.mesh.GetStatistics().pending > 0);
		CHECK(world.mesh.GetStatistics().pending <= 2 * 4);
		world.mesh.BuildAll();

		CHECK(world.mesh.GetRevision() > revision);
		CHECK(world.Path(from, to).length > before + 2.0f);
		// nothing walks on it
		CHECK_FALSE(world.mesh.FindNearestPoint({ 0.0f, 2.0f, 0.0f }, { 0.2f, 0.5f, 0.2f }));

		// the same again changes nothing
		world.mesh.SetSource(2, door);
		CHECK(world.mesh.GetStatistics().pending == 0);

		world.mesh.RemoveSource(2);
		world.mesh.BuildAll();
		CHECK(world.Path(from, to).length == doctest::Approx(before));
	}

	TEST_CASE("an outdated job is thrown away")
	{
		JobSystem jobs(2);
		World world(8.0f, SmallTiles(), &jobs);
		world.mesh.SetSource(1, Ground(8.0f));
		world.mesh.BuildAll();

		world.mesh.SetSource(2, Box({ 4.0f, 1.0f, 4.0f }, { 1.0f, 1.0f, 1.0f }));
		world.mesh.Update();
		world.mesh.SetSource(2, Box({ -4.0f, 1.0f, -4.0f }, { 1.0f, 1.0f, 1.0f }));
		world.mesh.BuildAll();

		CHECK(world.mesh.GetStatistics().discarded > 0);
		CHECK(world.IsWalkable({ 4.0f, 0.0f, 4.0f }));
		CHECK_FALSE(world.IsWalkable({ -4.0f, 0.0f, -4.0f }));
	}

	TEST_CASE("the same tiles with any number of workers")
	{
		const auto build = [](JobSystem* jobs)
			{
				World world(32.0f, SmallTiles(), jobs);
				world.mesh.SetSource(5, Ground(32.0f));
				world.mesh.SetSource(3, Box({ 3.0f, 1.0f, -2.0f }, { 4.0f, 1.0f, 1.0f }, Turn(0.0f, 0.7f, 0.0f)));
				world.mesh.SetSource(9, Source(std::make_shared<PhysicsCapsuleShape>(1.0f, 4.0f), { 16.0f, 1.0f, 16.0f }));
				world.mesh.SetSource(2, Source(Field(32.0f, 17, [](float x, float z) { return std::sin(x * 0.2f) + std::cos(z * 0.15f); }), { -32.0f, 2.0f, -32.0f }));
				world.mesh.BuildAll();

				return world.mesh.SaveTiles();
			};

		JobSystem one(1);
		JobSystem many(8);

		const std::vector<std::byte> alone = build(nullptr);

		CHECK(alone.size() > 1000);
		CHECK((build(&one) == alone));
		CHECK((build(&many) == alone));
	}

	TEST_CASE("saved tiles, and damaged ones")
	{
		World world;
		world.mesh.SetSource(1, Ground(16.0f));
		world.mesh.SetSource(2, Box({ 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 6.0f }));
		world.mesh.BuildAll();

		const std::vector<std::byte> saved = world.mesh.SaveTiles();

		NavigationMesh loaded(SmallTiles());
		loaded.LoadTiles(saved);

		CHECK(loaded.GetStatistics().tiles == world.mesh.GetStatistics().tiles);
		CHECK((loaded.SaveTiles() == saved));

		XMFLOAT3 corners[32];
		CHECK(loaded.FindPath({ -8.0f, 0.0f, 0.0f }, { 8.0f, 0.0f, 0.0f }, corners).length
			== world.Path({ -8.0f, 0.0f, 0.0f }, { 8.0f, 0.0f, 0.0f }).length);

		// bounds over loaded tiles don't build them again
		const NavigationMesh::BoundsId bounds = loaded.AddBounds({ { -16.0f, 0.0f, -16.0f }, { 16.0f, 1.0f, 16.0f } });
		CHECK(loaded.GetStatistics().pending == 0);
		loaded.RemoveBounds(bounds);
		CHECK(loaded.GetStatistics().tiles == 0);

		loaded.LoadTiles(saved);
		loaded.RemoveTiles({ { -16.0f, 0.0f, -16.0f }, { 16.0f, 1.0f, 16.0f } });
		CHECK(loaded.GetStatistics().tiles == 0);

		NavigationSettings other = SmallTiles();
		other.agentRadius = 0.6f;
		NavigationMesh wrong(other);
		CHECK_THROWS(wrong.LoadTiles(saved));

		for (const size_t size : { size_t(0), size_t(10), size_t(28), saved.size() / 2, saved.size() - 1 })
			CHECK_THROWS(loaded.LoadTiles(std::span(saved).first(size)));

		for (size_t i = 0; i < saved.size(); i += saved.size() / 97 + 1)
		{
			std::vector<std::byte> damaged = saved;
			damaged[i] ^= std::byte{ 0x10 };
			CHECK_THROWS(loaded.LoadTiles(damaged));
		}

		CHECK(loaded.GetStatistics().tiles == 0);
	}

	TEST_CASE("bounds are added and removed, as with the regions of a world")
	{
		NavigationMesh mesh(SmallTiles());
		mesh.SetSource(1, Ground(64.0f));

		const NavigationMesh::BoundsId left = mesh.AddBounds({ { -32.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 32.0f } });
		mesh.BuildAll();
		CHECK(mesh.GetStatistics().tiles == 4);

		const NavigationMesh::BoundsId right = mesh.AddBounds({ { 0.0f, 0.0f, 0.0f }, { 32.0f, 1.0f, 32.0f } });
		mesh.BuildAll();
		CHECK(mesh.GetStatistics().tiles == 8);

		XMFLOAT3 corners[16];
		CHECK(mesh.FindPath({ -30.0f, 0.0f, 10.0f }, { 30.0f, 0.0f, 20.0f }, corners).status == NavigationPathStatus::Complete);

		mesh.RemoveBounds(left);
		CHECK(mesh.GetStatistics().tiles == 4);
		CHECK_FALSE(mesh.FindNearestPoint({ -10.0f, 0.0f, 10.0f }));

		mesh.RemoveBounds(right);
		CHECK(mesh.GetStatistics().tiles == 0);
		CHECK(mesh.GetStatistics().bytes == 0);
		CHECK(mesh.GetStatistics().polygons == 0);
	}

	TEST_CASE("a mesh without tiles")
	{
		NavigationMesh mesh;
		NavigationCrowd crowd(mesh);

		CHECK_FALSE(mesh.FindNearestPoint({ 0.0f, 0.0f, 0.0f }));
		CHECK_FALSE(mesh.Raycast({ 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }));

		const auto agent = crowd.AddAgent({ 0.0f, 0.0f, 0.0f });
		crowd.SetGoal(agent, { 5.0f, 0.0f, 0.0f });

		for (int i = 0; i < 30; i++)
			crowd.Update(step);

		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::OffMesh);
		CHECK(crowd.GetAgent(agent).position.x == 0.0f);

		// it finds its way once there is ground
		mesh.SetSource(1, Ground(16.0f));
		mesh.AddBounds({ { -16.0f, 0.0f, -16.0f }, { 16.0f, 1.0f, 16.0f } });
		mesh.BuildAll();
		Walk(mesh, crowd, std::span(&agent, 1), 5.0f);

		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Arrived);
		CHECK(Distance(crowd.GetAgent(agent).position, { 5.0f, 0.0f, 0.0f }) < 0.4f);
	}

	TEST_CASE("goals which can't be reached")
	{
		World world;
		world.mesh.SetSource(1, Ground(16.0f));
		// a closed ring of walls
		for (std::uint64_t i = 0; i < 4; i++)
		{
			const float sign = i < 2 ? -1.0f : 1.0f;
			world.mesh.SetSource(2 + i, i % 2 == 0 ? Box({ 8.0f + 3.0f * sign, 1.0f, 8.0f }, { 0.3f, 1.0f, 3.3f })
				: Box({ 8.0f, 1.0f, 8.0f + 3.0f * sign }, { 3.3f, 1.0f, 0.3f }));
		}
		world.mesh.BuildAll();

		NavigationCrowd crowd(world.mesh);
		const auto agent = crowd.AddAgent({ -8.0f, 0.0f, -8.0f });

		crowd.SetGoal(agent, { 8.0f, 0.0f, 8.0f });
		Walk(world.mesh, crowd, std::span(&agent, 1), 20.0f);
		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Unreachable);

		for (int i = 0; i < 600; i++)
			crowd.Update(step);

		CHECK(Distance(crowd.GetAgent(agent).position, { 8.0f, 0.0f, 8.0f }) < 5.5f);

		// far above the ground there is nothing to walk to
		crowd.SetGoal(agent, { 0.0f, 30.0f, 0.0f });
		crowd.Update(step);
		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Unreachable);

		// the ring opens
		crowd.SetGoal(agent, { 8.0f, 0.0f, 8.0f });
		world.mesh.RemoveSource(2);
		world.mesh.BuildAll();
		Walk(world.mesh, crowd, std::span(&agent, 1), 30.0f);
		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Arrived);

		crowd.ClearGoal(agent);
		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Idle);
		crowd.RemoveAgent(agent);
		CHECK_THROWS(crowd.GetAgent(agent));
		CHECK(crowd.GetStatistics().agents == 0);
	}

	TEST_CASE("a crowd walks around a wall which appears")
	{
		World world(32.0f);
		world.mesh.SetSource(1, Ground(32.0f));
		world.mesh.BuildAll();

		NavigationCrowdSettings settings;
		settings.initialCapacity = 16; // it has to grow
		NavigationCrowd crowd(world.mesh, settings);

		std::vector<NavigationCrowd::AgentId> agents;

		for (int i = 0; i < 100; i++)
		{
			agents.push_back(crowd.AddAgent({ -24.0f + 1.2f * static_cast<float>(i % 10), 0.0f, -6.0f + 1.2f * static_cast<float>(i / 10) }));
			crowd.SetGoal(agents.back(), { 20.0f, 0.0f, 0.0f });
		}

		for (int i = 0; i < 120; i++)
			crowd.Update(step);

		const NavigationVolume none;
		const XMFLOAT3 wallHalf = { 0.5f, 1.5f, 14.0f };
		world.mesh.SetSource(2, Box({ 0.0f, 1.5f, 0.0f }, wallHalf));

		float deepest = 0.0f;
		bool isInside = false;

		const float time = Walk(world.mesh, crowd, agents, 60.0f, [&]()
			{
				for (size_t i = 0; i < agents.size(); i++)
				{
					const XMFLOAT3 position = crowd.GetAgent(agents[i]).position;

					isInside |= std::fabs(position.x) < wallHalf.x && std::fabs(position.z) < wallHalf.z;

					for (size_t j = i + 1; j < agents.size(); j++)
						deepest = (std::max)(deepest, 0.8f - Distance(position, crowd.GetAgent(agents[j]).position));
				}
			});

		INFO("seconds " << time << ", deepest overlap " << deepest);
		CHECK_FALSE(isInside);
		// bodies give way a little in a press, nobody stands in another
		CHECK(deepest < 0.4f);
		CHECK(time < 60.0f);

		for (const auto agent : agents)
		{
			CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Arrived);
			CHECK(Distance(crowd.GetAgent(agent).position, { 20.0f, 0.0f, 0.0f }) < 12.0f);
		}

		CHECK(crowd.GetStatistics().reused > 0);
	}

	TEST_CASE("long ways, longer than the corridor of the library")
	{
		// a winding way: walls with openings on alternating sides
		World world(96.0f);
		world.mesh.SetSource(1, Ground(96.0f));

		for (int i = 0; i < 30; i++)
			world.mesh.SetSource(2 + static_cast<std::uint64_t>(i), Box({ -90.0f + 6.0f * static_cast<float>(i), 1.0f, (i % 2 == 0) ? -6.0f : 6.0f },
				{ 0.5f, 1.0f, 90.0f }));

		world.mesh.BuildAll();

		NavigationCrowdSettings settings;
		settings.searchIterations = 64; // the search is spread over many updates
		NavigationCrowd crowd(world.mesh, settings);

		NavigationAgentSettings fast;
		fast.speed = 60.0f;
		fast.acceleration = 200.0f;

		const auto agent = crowd.AddAgent({ -93.0f, 0.0f, 0.0f }, fast);
		crowd.SetGoal(agent, { 93.0f, 0.0f, 0.0f });
		Walk(world.mesh, crowd, std::span(&agent, 1), 300.0f);

		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Arrived);
		CHECK(Distance(crowd.GetAgent(agent).position, { 93.0f, 0.0f, 0.0f }) < 0.5f);
	}

	TEST_CASE("tiles are removed under agents")
	{
		World world;
		world.mesh.SetSource(1, Ground(64.0f));
		const auto eastern = world.mesh.AddBounds({ { 16.0f, 0.0f, -16.0f }, { 48.0f, 1.0f, 16.0f } });
		world.mesh.BuildAll();

		NavigationCrowd crowd(world.mesh);
		const auto agent = crowd.AddAgent({ 40.0f, 0.0f, 0.0f });
		crowd.SetGoal(agent, { -8.0f, 0.0f, 0.0f });
		crowd.Update(step);

		world.mesh.RemoveBounds(eastern);

		for (int i = 0; i < 60; i++)
			crowd.Update(step);

		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::OffMesh);

		world.mesh.AddBounds({ { 16.0f, 0.0f, -16.0f }, { 48.0f, 1.0f, 16.0f } });
		world.mesh.BuildAll();
		Walk(world.mesh, crowd, std::span(&agent, 1), 30.0f);

		CHECK(crowd.GetAgent(agent).state == NavigationAgentState::Arrived);
	}

	TEST_CASE("the system takes bodies and agents of a scene")
	{
		TestApplication application;
		NavigationMesh mesh(SmallTiles());
		NavigationSystem navigation(mesh);
		navigation.Register(application.scene);

		const auto addBody = [&](XMFLOAT3 position, XMFLOAT3 half, PhysicsMotionType type)
			{
				const Entity entity = application.CreateEntityAt("body", position);

				PhysicsBodyDescription description;
				description.shape = std::make_shared<PhysicsBoxShape>(half);
				description.motionType = type;
				application.scene.AddPhysicsBody(entity, *application.physics, description);

				return entity;
			};

		addBody({ 0.0f, -0.5f, 0.0f }, { 16.0f, 0.5f, 16.0f }, PhysicsMotionType::Static);
		const Entity door = addBody({ 0.0f, 1.0f, 20.0f }, { 0.3f, 1.0f, 8.0f }, PhysicsMotionType::Kinematic);

		mesh.AddBounds({ { -16.0f, 0.0f, -16.0f }, { 16.0f, 1.0f, 16.0f } });

		const Entity walker = application.CreateEntityAt("walker", { -8.0f, 0.9f, 0.0f });
		NavigationAgentComponent& component = application.scene.GetRegistry().Add<NavigationAgentComponent>(walker);
		component.baseOffset = 0.9f;
		component.goal = XMFLOAT3{ 8.0f, 0.0f, 0.0f };

		const auto step30 = [&](int count)
			{
				for (int i = 0; i < count; i++)
					application.Step(1.0f / 30.0f);
			};

		const auto state = [&]() { return application.scene.GetRegistry().Get<NavigationAgentComponent>(walker).state; };

		step30(30);
		CHECK(state() == NavigationAgentState::Moving);
		CHECK(application.GetTransform(walker).GetPosition().y == doctest::Approx(0.9f).epsilon(0.2));

		// the door closes the way and the walker goes around it
		PhysicsSystem::Teleport(application.scene.GetRegistry(), door, { 0.0f, 1.0f, 0.0f }, noRotation);

		bool isInside = false;

		for (int i = 0; i < 400 && state() != NavigationAgentState::Arrived; i++)
		{
			application.Step(1.0f / 30.0f);
			const XMFLOAT3 position = application.GetTransform(walker).GetPosition();
			isInside |= i > 5 && std::fabs(position.x) < 0.3f && std::fabs(position.z) < 8.0f;
		}

		CHECK_FALSE(isInside);
		CHECK(state() == NavigationAgentState::Arrived);
		CHECK(Distance(application.GetTransform(walker).GetPosition(), { 8.0f, 0.0f, 0.0f }) < 0.4f);

		// an area, which is added and removed with its entity
		const Entity forbidden = application.CreateEntityAt("forbidden", { -8.0f, 0.0f, -8.0f });
		application.scene.GetRegistry().Add<NavigationAreaComponent>(forbidden).halfExtents = { 2.0f, 1.0f, 2.0f };
		step30(20);
		CHECK_FALSE(mesh.FindNearestPoint({ -8.0f, 0.0f, -8.0f }, { 0.1f, 0.5f, 0.1f }));

		application.scene.DestroyEntity(forbidden);
		application.scene.DestroyEntity(door);
		application.scene.DestroyEntity(walker);
		step30(20);

		CHECK(mesh.FindNearestPoint({ -8.0f, 0.0f, -8.0f }, { 0.1f, 0.5f, 0.1f }));
		CHECK(navigation.GetCrowd().GetStatistics().agents == 0);
	}

	TEST_CASE("the game moves an agent itself")
	{
		TestApplication application;
		NavigationMesh mesh(SmallTiles());
		NavigationSystem navigation(mesh);
		navigation.Register(application.scene);

		mesh.SetSource(1ull << 60, Ground(16.0f));
		mesh.AddBounds({ { -16.0f, 0.0f, -16.0f }, { 16.0f, 1.0f, 16.0f } });
		mesh.BuildAll();

		const Entity walker = application.CreateEntityAt("walker", { -5.0f, 0.0f, 0.0f });
		NavigationAgentComponent& component = application.scene.GetRegistry().Add<NavigationAgentComponent>(walker);
		component.movesTransform = false;
		component.goal = XMFLOAT3{ 5.0f, 0.0f, 0.0f };

		application.update = [&](float deltaTime)
			{
				const XMFLOAT3 velocity = application.scene.GetRegistry().Get<NavigationAgentComponent>(walker).desiredVelocity;
				const XMFLOAT3 position = application.GetTransform(walker).GetPosition();

				application.GetTransform(walker).SetPosition({ position.x + velocity.x * deltaTime, position.y, position.z + velocity.z * deltaTime });
			};

		for (int i = 0; i < 300; i++)
			application.Step(1.0f / 30.0f);

		CHECK(application.scene.GetRegistry().Get<NavigationAgentComponent>(walker).state == NavigationAgentState::Arrived);
		CHECK(Distance(application.GetTransform(walker).GetPosition(), { 5.0f, 0.0f, 0.0f }) < 0.5f);
	}

	TEST_CASE("components are saved with their settings")
	{
		TestApplication application;

		const Entity walker = application.CreateEntityAt("walker", { 1.0f, 2.0f, 3.0f });
		NavigationAgentComponent& agent = application.scene.GetRegistry().Add<NavigationAgentComponent>(walker);
		agent.radius = 0.7f;
		agent.speed = 2.0f;
		agent.movesTransform = false;
		agent.agentType = 3;
		agent.goal = XMFLOAT3{ 1.0f, 1.0f, 1.0f };

		const Entity road = application.CreateEntityAt("road", {});
		NavigationAreaComponent& area = application.scene.GetRegistry().Add<NavigationAreaComponent>(road);
		area.area = NavigationAreas::road;
		area.isBox = false;

		const SceneSaveResult saved = SceneFile::Save(application.scene);
		CHECK(saved.issues.empty());

		TestApplication other;
		const SceneLoadResult result = SceneFile::Load(other.scene, saved.data);
		CHECK(result.issues.empty());
		REQUIRE(result.entities.size() == 2);

		const NavigationAgentComponent& loaded = other.scene.GetRegistry().Get<NavigationAgentComponent>(result.entities[0]);
		CHECK(loaded.radius == 0.7f);
		CHECK(loaded.speed == 2.0f);
		CHECK_FALSE(loaded.movesTransform);
		CHECK(loaded.agentType == 3);
		CHECK_FALSE(loaded.goal.has_value());
		CHECK(other.scene.GetRegistry().Get<NavigationAreaComponent>(result.entities[1]).area == NavigationAreas::road);
		CHECK((SceneFile::Save(other.scene).data == saved.data));
	}

	TEST_CASE("edited terrain builds its tiles again")
	{
		TestApplication application;
		JobSystem jobs(4);
		NavigationMesh mesh(SmallTiles(), &jobs);
		NavigationSystem navigation(mesh);
		navigation.Register(application.scene);

		const Entity ground = AddTerrain(application.scene, *application.physics, MakeTile(64.0f, 65, [](float, float) { return 0.0f; }), {});

		mesh.AddBounds({ { 0.0f, -5.0f, 0.0f }, { 64.0f, 10.0f, 64.0f } });
		navigation.Synchronize(application.scene);
		mesh.BuildAll();

		const auto path = [&]()
			{
				std::vector<XMFLOAT3> corners(256);
				return mesh.FindPath({ 8.0f, 0.0f, 32.0f }, { 56.0f, 0.0f, 32.0f }, corners).status;
			};

		const auto isWalkable = [&](float x, float z) { return mesh.FindNearestPoint({ x, 0.0f, z }, { 0.1f, 0.5f, 0.1f }).has_value(); };

		CHECK(path() == NavigationPathStatus::Complete);

		// a change in the middle of one tile builds only that one, also the first, which gives the body a shape of its own
		for (const float x : { 8.0f, 24.0f })
		{
			const std::uint64_t builds = mesh.GetStatistics().builds;

			CHECK(TerrainEditing::SetHole(application.scene, { { x, 8.0f }, 1.5f }, true) > 0);
			BuildBySteps(application, mesh);

			CHECK(mesh.GetStatistics().builds == builds + 1);
			CHECK_FALSE(isWalkable(x, 8.0f));
			CHECK(isWalkable(x, 12.0f));
		}

		// holes across the whole ground stop
		const std::vector<std::uint8_t> holes(3 * 64, 1);
		TerrainEditing::SetHoles(application.scene, ground, { 31, 0, 3, 64 }, holes);
		BuildBySteps(application, mesh);
		CHECK(path() == NavigationPathStatus::Partial);

		TerrainEditing::SetHoles(application.scene, ground, { 31, 0, 3, 64 }, std::vector<std::uint8_t>(3 * 64, 0));
		BuildBySteps(application, mesh);
		CHECK(path() == NavigationPathStatus::Complete);

		// a wall of ground grows while jobs build, as with a brush which is held down
		const std::uint64_t revision = mesh.GetRevision();

		for (int i = 1; i <= 60; i++)
		{
			TerrainEditing::SetHeights(application.scene, ground, { 31, 0, 3, 65 }, std::vector<float>(3 * 65, 0.1f * static_cast<float>(i)));
			application.Step(step);
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}

		// tiles were swapped meanwhile
		CHECK(mesh.GetRevision() > revision);
		BuildBySteps(application, mesh);
		CHECK(path() == NavigationPathStatus::Partial);

		// what was built step by step is what is built at once
		{
			NavigationMesh whole(SmallTiles());
			const PhysicsComponent& physics = application.scene.GetRegistry().Get<PhysicsComponent>(ground);
			whole.SetSource(application.scene.GetRegistry().Get<IdComponent>(ground).id, Source(physics.description.shape, {}));
			whole.AddBounds({ { 0.0f, -5.0f, 0.0f }, { 64.0f, 10.0f, 64.0f } });
			whole.BuildAll();

			CHECK((whole.SaveTiles() == mesh.SaveTiles()));
		}

		TerrainEditing::SetHeights(application.scene, ground, { 31, 0, 3, 65 }, std::vector<float>(3 * 65, 0.0f));
		BuildBySteps(application, mesh);
		CHECK(path() == NavigationPathStatus::Complete);
		CHECK(mesh.GetError().empty());
	}

	TEST_CASE("terrain of streamed regions")
	{
		const RegionContent content;
		const AssetLibrary library(content.path);

		// 16 m has its borders on those of the regions, 12 m does not
		for (const float tileSize : { 16.0f, 12.0f })
		{
			CAPTURE(tileSize);

			TestApplication application;
			JobSystem jobs(4);

			NavigationSettings settings;
			settings.tileSize = tileSize;

			NavigationMesh mesh(settings, &jobs);
			NavigationSystem navigation(mesh);
			navigation.Register(application.scene);

			SceneLoadContext context;
			context.physics = application.physics.get();
			context.assets = &library;

			WorldStreaming streaming(content.description, jobs, application.scene, context, { 24.0f, 28.0f, 2 });

			std::map<int, NavigationMesh::BoundsId> bounds;

			streaming.SetLoadedCallback([&](WorldRegionCoordinates region, std::span<const Entity>, std::span<const std::string> issues)
				{
					CHECK(issues.empty());

					const float corner = static_cast<float>(region.x) * regionSize;
					bounds[region.x] = mesh.AddBounds({ { corner, -5.0f, 0.0f }, { corner + regionSize, 5.0f, regionSize } });
				});

			streaming.SetUnloadCallback([&](WorldRegionCoordinates region, std::span<const Entity>)
				{
					mesh.RemoveBounds(bounds.at(region.x));
					bounds.erase(region.x);
				});

			const auto frame = [&]()
				{
					streaming.Update();
					application.Step(step);
					jobs.UpdateMainThread(0.002f);
				};

			const auto setPoint = [&](XMFLOAT3 point) { streaming.SetPoints(std::span(&point, 1)); };

			const auto build = [&]()
				{
					frame();
					mesh.BuildAll();
				};

			// two regions, whose border the mesh crosses without a gap
			setPoint({ regionSize, 0.0f, 16.0f });
			streaming.LoadNow();
			build();
			REQUIRE(bounds.size() == 2);

			std::vector<XMFLOAT3> corners(256);
			const NavigationPath across = mesh.FindPath({ 4.0f, 0.0f, 16.0f }, { 60.0f, 0.0f, 16.0f }, corners);
			CHECK(across.status == NavigationPathStatus::Complete);
			CHECK(across.length < 57.0f);

			int gaps = 0;

			for (float z = 1.0f; z < regionSize - 1.0f; z += 0.5f)
			{
				const std::optional<NavigationRayHit> hit = mesh.Raycast({ 30.0f, GetRegionHeight(30.0f, z), z }, { 34.0f, GetRegionHeight(34.0f, z), z });
				gaps += !hit || hit->isBlocked;
			}

			CHECK(gaps == 0);

			// an agent walks through all regions, which are loaded around it
			const Entity walker = application.CreateEntityAt("walker", { 4.0f, GetRegionHeight(4.0f, 16.0f), 16.0f });
			NavigationAgentComponent& component = application.scene.GetRegistry().Add<NavigationAgentComponent>(walker);
			component.speed = 8.0f;

			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
			bool wasUnloaded = false;

			while (std::chrono::steady_clock::now() < end)
			{
				const XMFLOAT3 position = application.GetTransform(walker).GetPosition();
				setPoint(position);

				// a goal has to be on the mesh, so the game leads it through what is loaded
				const float ahead = (std::min)(124.0f, 8.0f * std::floor(position.x / 8.0f) + 20.0f);
				application.scene.GetRegistry().Get<NavigationAgentComponent>(walker).goal = XMFLOAT3{ ahead, GetRegionHeight(ahead, 16.0f), 16.0f };

				frame();
				wasUnloaded |= !bounds.empty() && bounds.begin()->first > 0;

				if (ahead == 124.0f && Distance(position, { 124.0f, 0.0f, 16.0f }) < 0.3f)
					break;

				std::this_thread::sleep_for(std::chrono::microseconds(500));
			}

			CHECK(wasUnloaded);
			CHECK(application.scene.GetRegistry().Get<NavigationAgentComponent>(walker).state == NavigationAgentState::Arrived);
			CHECK(Distance(application.GetTransform(walker).GetPosition(), { 124.0f, 0.0f, 16.0f }) < 0.5f);

			// unloaded regions leave neither tiles nor sources: over the same ground nothing is built
			streaming.UnloadAll();
			build();
			CHECK(bounds.empty());
			CHECK(mesh.GetStatistics().tiles == 0);
			CHECK(mesh.GetStatistics().pending == 0);

			mesh.AddBounds({ { 0.0f, -5.0f, 0.0f }, { regionCount * regionSize, 5.0f, regionSize } });
			mesh.BuildAll();
			CHECK(mesh.GetStatistics().tiles == 0);
			CHECK(mesh.GetError().empty());
		}
	}
}
