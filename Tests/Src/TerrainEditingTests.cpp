// changing terrain while running, saving it, loading it in the background and plants on it. None of it needs a GPU
#include "TestApplication.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/AssetPreparation.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Prefab.h"
#include "Scene/SceneFile.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainEditing.h"
#include "Terrain/TerrainFile.h"
#include "Terrain/TerrainFoliage.h"
#include "Terrain/TerrainQueries.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <process.h>

namespace
{
	using DirectX::XMFLOAT3;

	namespace fs = std::filesystem;

	constexpr float step = 0.02f;
	constexpr std::uint64_t assetId = 0x71u;
	constexpr std::uint64_t sceneId = 0x72u;

	TerrainTileData MakeHills(float size = 16.0f, std::uint32_t samples = 17, float lowest = -10.0f, float range = 40.0f)
	{
		TerrainTileData tile = TerrainTileData::Create(size, samples, lowest, range, { TerrainLayer{ "Grass" }, TerrainLayer{ "Rock" } }, 16);

		for (std::uint32_t z = 0; z < samples; z++)
			for (std::uint32_t x = 0; x < samples; x++)
				tile.SetSampleHeight(x, z, std::sin(0.4f * static_cast<float>(x)) + 0.5f * std::cos(0.7f * static_cast<float>(z)));

		return tile;
	}

	std::shared_ptr<const TerrainTileData> Share(TerrainTileData tile)
	{
		return std::make_shared<const TerrainTileData>(std::move(tile));
	}

	// an entity which draws the tile and, with physics, is its ground
	Entity AddGround(TestApplication& application, std::shared_ptr<const TerrainTileData> tile, XMFLOAT3 position = { 0.0f, 0.0f, 0.0f },
		bool hasBody = true)
	{
		const Entity entity = application.CreateEntityAt("ground", position);

		if (hasBody)
		{
			PhysicsBodyDescription description;
			description.shape = TerrainAssets::GetSharedShape(tile);
			description.motionType = PhysicsMotionType::Static;

			application.scene.AddPhysicsBody(entity, *application.physics, description);
		}

		application.scene.AddTerrain(entity, std::move(tile));

		return entity;
	}

	const TerrainTileData& GetTile(TestApplication& application, Entity entity)
	{
		return *application.scene.GetRegistry().Get<TerrainComponent>(entity).tile;
	}

	std::vector<Entity> GetGrounds(Scene& scene)
	{
		std::vector<std::pair<std::string, Entity>> found;

		scene.GetRegistry().ForEach<TerrainComponent>([&](Entity entity, const TerrainComponent&) { found.emplace_back(scene.GetDisplayName(entity), entity); });

		std::ranges::sort(found, {}, [](const auto& entry) { return entry.first; });

		std::vector<Entity> result;

		for (const auto& entry : found)
			result.push_back(entry.second);

		return result;
	}

	std::optional<float> CastDown(TestApplication& application, float x, float z)
	{
		const auto hit = application.physics->Raycast({ x, 100.0f, z }, { 0.0f, -1.0f, 0.0f }, 200.0f);

		if (!hit)
			return std::nullopt;

		return hit->point.y;
	}

	// the collider is where the queries say, also where there are holes. 'position' is that of the tile
	void CheckCollider(TestApplication& application, Entity entity, XMFLOAT3 position = { 0.0f, 0.0f, 0.0f })
	{
		const TerrainTileData& tile = GetTile(application, entity);
		float farthest = 0.0f;
		int wrongHoles = 0;

		for (std::uint32_t z = 0; z < tile.GetCellCount(); z++)
			for (std::uint32_t x = 0; x < tile.GetCellCount(); x++)
			{
				const float localX = (static_cast<float>(x) + 0.3f) * tile.GetCellSize();
				const float localZ = (static_cast<float>(z) + 0.6f) * tile.GetCellSize();

				const std::optional<float> hit = CastDown(application, position.x + localX, position.z + localZ);

				if (TerrainQueries::IsHole(tile, localX, localZ))
					wrongHoles += hit.has_value();
				else if (!hit)
					wrongHoles++;
				else
					farthest = std::max(farthest, std::fabs(*hit - position.y - *TerrainQueries::GetHeight(tile, localX, localZ)));
			}

		CHECK(wrongHoles == 0);
		CHECK(farthest < 0.01f);
	}

	// a library with one imported tile, made by hand
	struct Content
	{
		fs::path path;
		TerrainTileData tile = MakeHills();

		explicit Content(const std::string& name)
			:
			// both configurations may be tested at the same time
			path(fs::temp_directory_path() / (name + std::to_string(_getpid())))
		{
			std::error_code error;
			fs::remove_all(path, error);
			fs::create_directories(path);

			Add(assetId, AssetType::Terrain, "Assets/Terrain/hills.terrain", TerrainFile::version, TerrainFile::Write(tile));
		}

		~Content()
		{
			std::error_code error;
			fs::remove_all(path, error);
		}

		void Add(std::uint64_t id, AssetType type, const std::string& name, std::uint32_t version, std::span<const std::byte> data)
		{
			AssetInfo info;
			info.id = AssetId(id);
			info.type = type;
			info.path = name;
			info.fileName = info.id.ToString();

			AssetFile::Write(path / info.fileName, type, version, data);
			infos.push_back(std::move(info));

			AssetIndex::Save(path, infos);
		}

		std::vector<AssetInfo> infos;
	};

	// two grounds of the asset, one of a changed copy of it, two which share a tile made in code, and a collider of no tile
	void Fill(TestApplication& application, const AssetLibrary& library)
	{
		const std::shared_ptr<const TerrainTileData> asset = TerrainAssets::GetShared(library, AssetId(assetId));
		const std::shared_ptr<const TerrainTileData> made = Share(MakeHills(16.0f, 9));

		const auto add = [&](const std::string& name, const std::shared_ptr<const TerrainTileData>& tile, float x, float z)
			{
				const Entity entity = AddGround(application, tile, { x, 0.0f, z });
				application.scene.GetRegistry().Get<NameComponent>(entity).name = name;

				return entity;
			};

		add("a asset", asset, 0.0f, 0.0f);
		add("b asset", asset, 100.0f, 0.0f);
		const Entity changed = add("c changed", asset, 200.0f, 0.0f);
		add("d made", made, 300.0f, 0.0f);
		add("e made", made, 400.0f, 0.0f);

		CHECK(TerrainEditing::Raise(application.scene, { { 208.0f, 8.0f }, 4.0f, 0.5f }, 5.0f) > 0);
		TerrainEditing::SetHole(application.scene, { { 203.0f, 3.0f }, 1.5f }, true);

		// not applied yet, the collider has to be saved as that of the tile nevertheless
		static_cast<void>(changed);

		const std::vector<std::uint16_t> heights(5 * 5, 30000);

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsHeightFieldShape>(5, 8.0f, -1.0f, 4.0f, heights);
		description.motionType = PhysicsMotionType::Static;

		application.scene.AddPhysicsBody(application.CreateEntityAt("collider", { 500.0f, 0.0f, 0.0f }), *application.physics, description);
		application.Step(step);
	}

	// what Fill made, in a loaded scene
	void CheckFilled(TestApplication& application, const Content& content, const AssetLibrary& library)
	{
		const std::vector<Entity> grounds = GetGrounds(application.scene);
		REQUIRE(grounds.size() == 5);

		application.Step(step);

		const auto getComponent = [&](size_t index) -> TerrainComponent& { return application.scene.GetRegistry().Get<TerrainComponent>(grounds[index]); };

		const std::shared_ptr<const TerrainTileData> asset = TerrainAssets::GetShared(library, AssetId(assetId));
		CHECK(getComponent(0).tile == asset);
		CHECK(getComponent(1).tile == asset);
		CHECK(getComponent(2).tile != asset);
		CHECK(getComponent(3).tile == getComponent(4).tile);
		CHECK(getComponent(2).tile->heights != content.tile.heights);
		CHECK(getComponent(2).tile->holes != content.tile.holes);
		CHECK(getComponent(2).tile->weights == content.tile.weights);

		const auto getShape = [&](size_t index) { return application.scene.GetRegistry().Get<PhysicsComponent>(grounds[index]).description.shape; };

		// shared, not a copy for each entity
		CHECK(getShape(0) == TerrainAssets::GetSharedShape(asset));
		CHECK(getShape(0) == getShape(1));
		CHECK(getShape(3) == getShape(4));

		for (size_t i = 0; i < grounds.size(); i++)
			CheckCollider(application, grounds[i], { 100.0f * static_cast<float>(i), 0.0f, 0.0f });

		CHECK(CastDown(application, 504.0f, 4.0f).value_or(0.0f) == doctest::Approx(-1.0f + 30000.0f * 4.0f / 65535.0f).epsilon(0.001));
	}
}

TEST_SUITE("TerrainEditing")
{
	TEST_CASE("A scene file holds tiles of assets as references, others with their content, and their colliders")
	{
		const Content content("teleios_terrain_scene");
		const AssetLibrary library(content.path);

		TestApplication application;
		Fill(application, library);

		const SceneSaveResult saved = SceneFile::Save(application.scene, &library);

		for (const std::string& issue : saved.issues)
			MESSAGE(issue);

		CHECK(saved.issues.empty());
		CHECK(SceneFile::CheckContent(saved.data));

		// two tiles with their content and the collider, whose heights are stored once
		const size_t assetSize = TerrainFile::Write(content.tile).size();
		CHECK(saved.data.size() < 3 * assetSize + 8 * 1024);

		TestApplication loaded;
		SceneLoadContext context{ nullptr, loaded.physics.get() };
		context.assets = &library;

		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, context);

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.empty());
		CheckFilled(loaded, content, library);

		// the same again from what was loaded, and a change of it which leaves the asset alone
		const SceneSaveResult second = SceneFile::Save(loaded.scene, &library);
		CHECK(second.data.size() == saved.data.size());

		const Entity first = GetGrounds(loaded.scene).front();
		CHECK(TerrainEditing::Raise(loaded.scene, { { 8.0f, 8.0f }, 3.0f }, 2.0f) > 0);
		loaded.Step(step);

		CHECK(GetTile(loaded, first).heights != content.tile.heights);
		CHECK(TerrainAssets::GetShared(library, AssetId(assetId))->heights == content.tile.heights);
		CheckCollider(loaded, first);
	}

	TEST_CASE("Without physics terrain is loaded, and a missing asset leaves out what uses it")
	{
		const Content content("teleios_terrain_missing");
		const AssetLibrary library(content.path);

		TestApplication application;
		Fill(application, library);

		const std::vector<std::byte> data = SceneFile::Save(application.scene, &library).data;

		{
			Content other("teleios_terrain_other");
			other.infos.clear();
			other.Add(0x99u, AssetType::Terrain, "Assets/Terrain/else.terrain", TerrainFile::version, TerrainFile::Write(other.tile));

			const AssetLibrary without(other.path);

			TestApplication loaded;
			SceneLoadContext context{ nullptr, loaded.physics.get() };
			context.assets = &without;

			const SceneLoadResult result = SceneFile::Load(loaded.scene, data, context);

			// terrain and body of the two entities of the asset
			CHECK(result.issues.size() == 4);

			for (const std::string& issue : result.issues)
				CHECK(issue.find("not imported") != std::string::npos);

			CHECK(GetGrounds(loaded.scene).size() == 3);
		}

		// a scene with terrain and no bodies needs no physics
		TestApplication bare;
		AddGround(bare, Share(MakeHills()), {}, false);

		const std::vector<std::byte> bareData = SceneFile::Save(bare.scene).data;

		TestApplication loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, bareData, {});

		CHECK(result.issues.empty());
		REQUIRE(GetGrounds(loaded.scene).size() == 1);
		CHECK(GetTile(loaded, GetGrounds(loaded.scene).front()).heights == MakeHills().heights);
	}

	TEST_CASE("Damaged terrain in a scene throws and leaves nothing behind")
	{
		TestApplication application;
		AddGround(application, Share(MakeHills()));

		const std::vector<std::byte> data = SceneFile::Save(application.scene).data;

		// the samples per side in the content of the tile, and the end of the data
		std::vector<std::byte> damaged = data;
		const std::vector<std::byte> tile = TerrainFile::Write(MakeHills());

		const auto found = std::ranges::search(damaged, tile);
		REQUIRE_FALSE(found.empty());

		for (std::byte& value : std::span(damaged).subspan(found.begin() - damaged.begin(), 64))
			value = ~value;

		for (const std::span<const std::byte> broken : { std::span<const std::byte>(damaged), std::span<const std::byte>(data).first(data.size() - 100) })
		{
			TestApplication loaded;

			CHECK_THROWS(SceneFile::Load(loaded.scene, broken, { nullptr, loaded.physics.get() }));
			loaded.Step(step);
			CHECK(loaded.scene.GetRegistry().GetEntityCount() == 0);
		}
	}

	TEST_CASE("Terrain of scenes and prefabs is read and cooked in jobs")
	{
		Content content("teleios_terrain_prepare");

		{
			const AssetLibrary library(content.path);

			TestApplication application;
			Fill(application, library);

			content.Add(sceneId, AssetType::Scene, "Assets/Scenes/terrain.scene", SceneFile::version, SceneFile::Save(application.scene, &library).data);
		}

		const AssetLibrary library(content.path);

		TestApplication loaded;
		SceneLoadContext context{ nullptr, loaded.physics.get() };
		context.assets = &library;

		{
			AssetPreparation preparation = AssetPreparation::PrepareScene(*loaded.scene.GetJobSystem(), context, AssetId(sceneId));
			preparation.Wait();

			CHECK(preparation.IsDone());
			CHECK_MESSAGE(!preparation.HasFailed(), preparation.GetError());

			// there before the load asks for them
			const std::shared_ptr<const TerrainTileData> asset = TerrainAssets::GetShared(library, AssetId(assetId));
			CHECK(asset.use_count() > 1);
			CHECK(TerrainAssets::FindSharedShape(asset) != nullptr);

			const SceneLoadResult result = SceneFile::LoadAsset(loaded.scene, AssetId(sceneId), context);
			CHECK(result.issues.empty());
		}

		CheckFilled(loaded, content, library);

		// a prefab of one ground
		TestApplication source;
		AddGround(source, Share(MakeHills(16.0f, 33)));
		source.scene.UpdateHeadless();

		const PrefabCreateResult created = Prefab::CreateFromEntity(source.scene, GetGrounds(source.scene).front());
		REQUIRE(created.prefab != nullptr);
		CHECK(created.issues.empty());

		content.Add(0x73u, AssetType::Prefab, "Assets/Prefabs/ground.prefab", SceneFile::version, created.prefab->GetData());

		const AssetLibrary updated(content.path);

		TestApplication target;
		SceneLoadContext targetContext{ nullptr, target.physics.get() };
		targetContext.assets = &updated;

		AssetPreparation preparation = AssetPreparation::PreparePrefab(*target.scene.GetJobSystem(), targetContext, AssetId(0x73u));
		preparation.Wait();

		CHECK_MESSAGE(!preparation.HasFailed(), preparation.GetError());

		const std::shared_ptr<Prefab> prefab = Prefab::GetShared(AssetId(0x73u), &updated);
		const PrefabInstance first = prefab->Instantiate(target.scene, targetContext);
		const PrefabInstance second = prefab->Instantiate(target.scene, targetContext, { XMFLOAT3{ 100.0f, 0.0f, 0.0f } });

		CHECK(first.issues.empty());
		CHECK(second.issues.empty());

		const std::vector<Entity> grounds = GetGrounds(target.scene);
		REQUIRE(grounds.size() == 2);
		CHECK(&GetTile(target, grounds[0]) == &GetTile(target, grounds[1]));

		target.Step(step);
		CheckCollider(target, second.root, { 100.0f, 0.0f, 0.0f });

		// the instances share the tile until one of them is changed
		CHECK(TerrainEditing::Raise(target.scene, { { 108.0f, 8.0f }, 3.0f }, 2.0f) > 0);
		target.Step(step);

		CHECK(&GetTile(target, first.root) != &GetTile(target, second.root));
		CHECK(GetTile(target, first.root).heights == MakeHills(16.0f, 33).heights);
		CheckCollider(target, first.root);
		CheckCollider(target, second.root, { 100.0f, 0.0f, 0.0f });
	}

	TEST_CASE("A changed tile gets its own copy, others which share it stay")
	{
		TestApplication application;
		const std::shared_ptr<const TerrainTileData> tile = Share(MakeHills());
		const std::vector<std::uint16_t> heights = tile->heights;

		const Entity first = AddGround(application, tile);
		const Entity second = AddGround(application, tile, { 100.0f, 0.0f, 0.0f });

		// nothing under the brush, so nothing is copied
		CHECK(TerrainEditing::Raise(application.scene, { { -50.0f, 8.0f }, 3.0f }, 2.0f) == 0);
		CHECK(&GetTile(application, first) == tile.get());

		CHECK(TerrainEditing::Raise(application.scene, { { 8.0f, 8.0f }, 3.0f }, 2.0f) > 0);
		application.Step(step);

		CHECK(tile->heights == heights);
		CHECK(&GetTile(application, second) == tile.get());
		CHECK(&GetTile(application, first) != tile.get());
		CHECK(GetTile(application, first).GetSampleHeight(8, 8) == doctest::Approx(tile->GetSampleHeight(8, 8) + 2.0f).epsilon(0.001));
		CheckCollider(application, first);
		CheckCollider(application, second, { 100.0f, 0.0f, 0.0f });

		// a changed tile which is given to another entity is copied, as it belongs to the first
		const Entity third = application.scene.CreateEntity("third");
		application.scene.AddTerrain(third, application.scene.GetRegistry().Get<TerrainComponent>(first).tile);
		CHECK(&GetTile(application, third) != &GetTile(application, first));
		CHECK(GetTile(application, third).heights == GetTile(application, first).heights);

		// functions which throw change nothing
		const std::vector<float> values(4, 1.0f);
		CHECK_THROWS(TerrainEditing::SetHeights(application.scene, second, { 16, 0, 2, 2 }, values));
		CHECK_THROWS(TerrainEditing::SetHeights(application.scene, second, { 0, 0, 2, 3 }, values));
		CHECK_THROWS(TerrainEditing::Raise(application.scene, { { 8.0f, 8.0f }, -1.0f }, 2.0f));
		CHECK_THROWS(TerrainEditing::Raise(application.scene, { { 8.0f, 8.0f }, 1.0f }, std::numeric_limits<float>::quiet_NaN()));
		CHECK(&GetTile(application, second) == tile.get());
	}

	TEST_CASE("Brushes keep shared edges and corners equal, also with other height ranges")
	{
		for (const bool isSameRange : { true, false })
		{
			CAPTURE(isSameRange);

			const auto build = [&](TestApplication& application)
				{
					// four flat tiles around the origin, whose bases and ranges differ
					int index = 0;

					for (const float z : { -16.0f, 0.0f })
						for (const float x : { -16.0f, 0.0f })
						{
							const float lowest = isSameRange ? -10.0f : -10.0f - 3.3f * static_cast<float>(index);
							const float range = isSameRange ? 40.0f : 25.0f + 17.7f * static_cast<float>(index);
							const float base = isSameRange ? 0.0f : 1.5f * static_cast<float>(index % 2);

							TerrainTileData tile = TerrainTileData::Create(16.0f, 17, lowest, range, { TerrainLayer{ "Ground" } }, 16);

							for (std::uint16_t& height : tile.heights)
								height = tile.QuantizeHeight(-base);

							const Entity entity = AddGround(application, Share(std::move(tile)), { x, base, z });
							application.scene.GetRegistry().Get<NameComponent>(entity).name = std::to_string(index++);
						}
				};

			const auto change = [](TestApplication& application)
				{
					// over the corner, along an edge and beyond what the ranges can hold
					TerrainEditing::Raise(application.scene, { { 0.3f, -0.2f }, 6.0f, 0.7f }, 4.0f);
					TerrainEditing::Raise(application.scene, { { 0.0f, 8.0f }, 3.0f, 1.0f }, -2.0f);
					TerrainEditing::Flatten(application.scene, { { -7.0f, 0.0f }, 5.0f, 0.3f }, 6.0f, 1.0f);
					TerrainEditing::Smooth(application.scene, { { 0.0f, 0.0f }, 7.0f, 0.5f }, 0.8f);
					TerrainEditing::Raise(application.scene, { { 0.0f, -8.0f }, 3.0f, 0.5f }, 500.0f);
					TerrainEditing::Smooth(application.scene, { { 1.0f, -7.0f }, 5.0f, 0.5f }, 1.0f);
				};

			TestApplication application;
			build(application);
			change(application);
			application.Step(step);

			const std::vector<Entity> grounds = GetGrounds(application.scene);
			REQUIRE(grounds.size() == 4);

			const auto getHeight = [&](size_t tile, std::uint32_t x, std::uint32_t z)
				{
					return application.GetTransform(grounds[tile]).GetPosition().y + GetTile(application, grounds[tile]).GetSampleHeight(x, z);
				};

			float farthest = 0.0f;

			for (std::uint32_t i = 0; i < 17; i++)
			{
				farthest = std::max(farthest, std::fabs(getHeight(0, 16, i) - getHeight(1, 0, i)));
				farthest = std::max(farthest, std::fabs(getHeight(2, 16, i) - getHeight(3, 0, i)));
				farthest = std::max(farthest, std::fabs(getHeight(0, i, 16) - getHeight(2, i, 0)));
				farthest = std::max(farthest, std::fabs(getHeight(1, i, 16) - getHeight(3, i, 0)));
			}

			// the corner of all four
			const float corner = getHeight(0, 16, 16);
			farthest = std::max({ farthest, std::fabs(corner - getHeight(1, 0, 16)), std::fabs(corner - getHeight(2, 16, 0)), std::fabs(corner - getHeight(3, 0, 0)) });

			if (isSameRange)
				CHECK(farthest == 0.0f);
			else
				CHECK(farthest <= (25.0f + 3.0f * 17.7f) / 65535.0f);

			CHECK(corner != 0.0f);

			for (size_t i = 0; i < grounds.size(); i++)
				CheckCollider(application, grounds[i], application.GetTransform(grounds[i]).GetPosition());

			// the same changes give the same ground
			TestApplication again;
			build(again);
			change(again);

			const std::vector<Entity> others = GetGrounds(again.scene);

			for (size_t i = 0; i < grounds.size(); i++)
				CHECK(GetTile(again, others[i]).heights == GetTile(application, grounds[i]).heights);
		}
	}

	TEST_CASE("The collider follows changes beyond its old bounds, and holes both ways")
	{
		TestApplication application;
		TerrainTileData flat = TerrainTileData::Create(32.0f, 33, -20.0f, 60.0f);

		for (std::uint16_t& height : flat.heights)
			height = flat.QuantizeHeight(0.0f);

		const Entity ground = AddGround(application, Share(flat));
		application.Step(step);

		const auto check = [&]()
			{
				application.Step(step);
				CheckCollider(application, ground);
			};

		// far above the highest and below the lowest height which the field had when it was cooked
		CHECK(TerrainEditing::Raise(application.scene, { { 8.0f, 8.0f }, 4.0f }, 25.0f) > 0);
		check();
		CHECK(CastDown(application, 8.0f, 8.0f).value_or(0.0f) == doctest::Approx(25.0f).epsilon(0.001));

		CHECK(TerrainEditing::Raise(application.scene, { { 24.0f, 24.0f }, 4.0f }, -18.0f) > 0);
		check();

		// a ray along the ground hits the new hill, which only works with bounds which cover it
		const auto hit = application.physics->Raycast({ -5.0f, 20.0f, 8.0f }, { 1.0f, 0.0f, 0.0f }, 100.0f);
		REQUIRE(hit);
		CHECK(hit->point.x > 2.0f);
		CHECK(hit->point.x < 8.0f);

		CHECK(TerrainEditing::SetHole(application.scene, { { 16.0f, 16.0f }, 3.0f }, true) > 0);
		check();
		CHECK_FALSE(CastDown(application, 16.0f, 16.0f));

		CHECK(TerrainEditing::SetHole(application.scene, { { 16.0f, 16.0f }, 5.0f }, false) > 0);
		check();
		CHECK(CastDown(application, 16.0f, 16.0f));

		// single values, several changes before one step
		const std::vector<float> heights(3 * 4, 7.0f);
		const std::vector<std::uint8_t> holes(2 * 2, 1);
		TerrainEditing::SetHeights(application.scene, ground, { 30, 0, 3, 4 }, heights);
		TerrainEditing::SetHoles(application.scene, ground, { 0, 30, 2, 2 }, holes);

		for (int i = 0; i < 20; i++)
			TerrainEditing::Flatten(application.scene, { { 4.0f + static_cast<float>(i), 20.0f }, 2.0f }, 3.0f, 0.7f);

		check();

		const std::vector<std::uint8_t> weights = { 10, 30, 40 };
		CHECK_THROWS(TerrainEditing::SetWeights(application.scene, ground, { 0, 0, 2, 1 }, weights));
	}

	TEST_CASE("A body which rests on the ground falls through a new hole")
	{
		TestApplication application;
		const Entity ground = AddGround(application, Share(TerrainTileData::Create(32.0f, 33, 0.0f, 10.0f)));

		std::vector<Entity> balls;

		for (const float x : { 8.0f, 24.0f })
		{
			const Entity ball = application.CreateEntityAt("ball", { x, 0.6f, 16.0f });

			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 0.5f, 0.5f, 0.5f });

			application.scene.AddPhysicsBody(ball, *application.physics, description);
			balls.push_back(ball);
		}

		const auto getBody = [&](Entity entity) -> PhysicsBody& { return *application.scene.GetRegistry().Get<PhysicsComponent>(entity).body; };

		for (int i = 0; i < 300; i++)
			application.Step(step);

		REQUIRE(getBody(balls[0]).IsSleeping());
		REQUIRE(getBody(balls[1]).IsSleeping());

		// the way of a server: a change in a fixed step
		application.fixedUpdate = [&](float)
			{
				TerrainEditing::SetHole(application.scene, { { 8.0f, 16.0f }, 3.0f }, true);
				application.fixedUpdate = nullptr;
			};

		for (int i = 0; i < 100; i++)
			application.Step(step);

		CHECK(getBody(balls[0]).GetPose().position.y < -3.0f);
		CHECK(getBody(balls[1]).IsSleeping());
		CHECK(getBody(balls[1]).GetPose().position.y == doctest::Approx(0.5f).epsilon(0.05));
		// and one which is lifted with the ground under it, a little in each step. A jump above it would bury it
		application.fixedUpdate = [&](float)
			{
				if (application.GetTransform(ground).GetPosition().y == 0.0f && TerrainQueries::GetHeight(GetTile(application, ground), 24.0f, 16.0f) < 2.0f)
					TerrainEditing::Raise(application.scene, { { 24.0f, 16.0f }, 6.0f, 0.3f }, 0.02f);
			};

		for (int i = 0; i < 300; i++)
			application.Step(step);

		CHECK(getBody(balls[1]).GetPose().position.y == doctest::Approx(2.5f).epsilon(0.05));

		for (const Entity ball : balls)
			application.scene.DestroyEntity(ball);

		application.Step(step);
		CheckCollider(application, ground);
	}

	TEST_CASE("Painted weights stay normalized")
	{
		TestApplication application;
		TerrainTileData tile = TerrainTileData::Create(16.0f, 17, 0.0f, 10.0f, { TerrainLayer{ "Grass" }, TerrainLayer{ "Rock" }, TerrainLayer{ "Sand" } }, 32);
		const Entity ground = AddGround(application, Share(tile), {}, false);
		const Entity single = AddGround(application, Share(TerrainTileData::Create(16.0f, 17, 0.0f, 10.0f)), { 16.0f, 0.0f, 0.0f }, false);

		for (int i = 0; i < 5; i++)
		{
			TerrainEditing::Paint(application.scene, { { 10.0f, 8.0f }, 7.0f, 0.8f }, 1, 0.4f);
			TerrainEditing::Paint(application.scene, { { 14.0f, 8.0f }, 5.0f, 0.8f }, 2, 0.01f);
		}

		TerrainEditing::Paint(application.scene, { { 10.0f, 8.0f }, 2.0f }, 2, 1.0f);

		const TerrainTileData& painted = GetTile(application, ground);

		for (std::uint32_t z = 0; z < painted.weightResolution; z++)
			for (std::uint32_t x = 0; x < painted.weightResolution; x++)
				REQUIRE(painted.GetWeight(0, x, z) + painted.GetWeight(1, x, z) + painted.GetWeight(2, x, z) == 255);

		CHECK(TerrainQueries::GetStrongestLayer(painted, 10.0f, 8.0f) == 2u);
		CHECK(TerrainQueries::GetStrongestLayer(painted, 6.0f, 8.0f) == 1u);
		CHECK(TerrainQueries::GetStrongestLayer(painted, 1.0f, 1.0f) == 0u);

		// a tile without that layer stays as it is, and shared
		CHECK(GetTile(application, single).changes.GetRevision() == 0);

		const std::vector<std::uint8_t> weights = { 10, 0, 30, 0, 60, 0 };
		TerrainEditing::SetWeights(application.scene, ground, { 0, 0, 2, 1 }, weights);

		CHECK(GetTile(application, ground).GetWeight(0, 0, 0) == 26);
		CHECK(GetTile(application, ground).GetWeight(2, 0, 0) == 153);
		CHECK(GetTile(application, ground).GetWeight(0, 1, 0) == 255);
	}

	TEST_CASE("Plants grow on the allowed ground, square by square")
	{
		TestApplication application;
		TerrainTileData tile = TerrainTileData::Create(32.0f, 33, 0.0f, 10.0f, { TerrainLayer{ "Grass" }, TerrainLayer{ "Rock" } }, 32);
		AddGround(application, Share(tile), {}, false);

		// rock on one side, a hole in a corner
		TerrainEditing::Paint(application.scene, { { 32.0f, 16.0f }, 12.0f, 0.0f }, 1, 1.0f);
		TerrainEditing::SetHole(application.scene, { { 4.0f, 4.0f }, 3.0f }, true);

		FoliageKind kind;
		kind.vertices = Foliage::CreateGrassTuft(3, 0.3f, 0.03f, 0.1f);

		const TerrainFoliage::Rules rules{ { "Grass" } };
		const FoliageScatterSettings settings;
		const auto squares = TerrainFoliage::GetSquares({ -4.0f, 0.0f }, { 32.0f, 32.0f }, 16.0f);

		CHECK(squares.size() == 6);
		CHECK(TerrainFoliage::GetSquares({ 15.0f, 1.0f }, { 17.0f, 2.0f }, 16.0f).size() == 2);

		const auto scatter = [&]()
			{
				const TerrainFoliage::Ground ground(application.scene);
				std::vector<FoliageField> fields;

				for (const TerrainFoliage::Square square : squares)
					fields.push_back(TerrainFoliage::ScatterSquare(ground, rules, settings, 16.0f, square, { kind }));

				return fields;
			};

		const std::vector<FoliageField> before = scatter();
		size_t count = 0;

		for (const FoliageField& field : before)
			for (const FoliageInstance& instance : field.instances)
			{
				count++;
				REQUIRE(instance.position.x >= 0.0f); // nothing grows beside the tile
				REQUIRE(std::hypot(instance.position.x - 4.0f, instance.position.z - 4.0f) > 1.5f);
				REQUIRE(std::hypot(instance.position.x - 32.0f, instance.position.z - 16.0f) > 11.0f);
			}

		CHECK(count > 3000);

		// ground which is raised in one square changes the plants of that one
		TerrainEditing::Raise(application.scene, { { 8.0f, 24.0f }, 4.0f }, 3.0f);
		const std::vector<FoliageField> after = scatter();

		for (size_t i = 0; i < squares.size(); i++)
		{
			CAPTURE(i);
			REQUIRE(after[i].instances.size() == before[i].instances.size());

			const bool isChanged = !std::ranges::equal(after[i].instances, before[i].instances, {},
				[](const FoliageInstance& instance) { return instance.position.y; }, [](const FoliageInstance& instance) { return instance.position.y; });

			CHECK(isChanged == (squares[i] == TerrainFoliage::Square{ 0, 1 }));
		}
	}
}
