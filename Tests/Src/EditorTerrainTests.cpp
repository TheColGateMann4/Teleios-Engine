// terrain and painted foliage in the editor: making it, the strokes of the brushes, their undo and what files keep
#include "EditorTestTools.h"

#include "EditorTerrain.h"
#include "EditorTerrainTool.h"

#include "Physics/PhysicsWorld.h"
#include "Scene/PaintedFoliageSystem.h"
#include "Scene/Components/PaintedFoliageComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainQueries.h"

#include <doctest/doctest.h>

#include <chrono>
#include <random>

using EditorTest::World;

namespace
{
	EditorTerrainOptions SmallOptions(std::uint32_t tiles = 2)
	{
		EditorTerrainOptions options;
		options.size = 32.0f;
		options.heightSamples = 65;
		options.weightResolution = 64;
		options.tilesX = tiles;
		options.tilesZ = tiles;

		return options;
	}

	void MakeTerrain(World& world, const EditorTerrainOptions& options = SmallOptions())
	{
		world.Frame([&]() { CHECK(EditorTerrain::Create(*world.document, options, { 0.0f, 0.0f, 0.0f })); });
	}

	// straight down, 100 points of the window are about a metre of ground at height 0
	ScreenView TopView(float x = 0.0f, float z = 0.0f, float height = 40.0f)
	{
		ScreenView view;
		view.size = { 1000.0f, 1000.0f };
		DirectX::XMStoreFloat4x4(&view.view, DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(x, height, z, 1.0f), DirectX::XMVectorSet(x, 0.0f, z, 1.0f),
			DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)));
		DirectX::XMStoreFloat4x4(&view.projection, DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2, 1.0f, 0.1f, 500.0f));

		return view;
	}

	DirectX::XMFLOAT2 ToWindow(const ScreenView& view, float x, float z)
	{
		const std::optional<DirectX::XMFLOAT3> point = ScenePicking::ToScreen(view, { x, 0.0f, z });

		return { point->x, point->y };
	}

	// a stroke from one point of the ground to another, with the frames of that rate
	void Stroke(World& world, EditorTerrainTool& tool, DirectX::XMFLOAT2 from, DirectX::XMFLOAT2 to, float seconds = 0.5f, int rate = 60,
		bool isInverted = false)
	{
		const ScreenView view = TopView();
		const int frames = static_cast<int>(std::lround(seconds * static_cast<float>(rate)));

		for (int i = 0; i <= frames + 1; i++)
		{
			const float part = frames > 0 ? static_cast<float>((std::min)(i, frames)) / static_cast<float>(frames) : 0.0f;

			BrushInput input;
			input.point = ToWindow(view, from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part);
			input.isPressed = i == 0;
			input.isDown = i <= frames;
			input.isInverted = isInverted;
			input.deltaTime = 1.0f / static_cast<float>(rate);

			world.Frame([&]() { tool.Update(*world.document, view, input); });
		}
	}

	const TerrainTileData& Tile(World& world, Entity entity)
	{
		return *world.GetRegistry().Get<TerrainComponent>(entity).tile;
	}

	float GroundHeight(World& world, float x, float z)
	{
		const Entity entity = EditorTerrain::FindTileAt(*world.document, x, z);
		REQUIRE_FALSE(entity.IsNull());

		const DirectX::XMFLOAT3 position = EditorTerrain::GetPosition(world.app.scene, entity);

		return position.y + TerrainQueries::GetHeight(Tile(world, entity), x - position.x, z - position.z).value();
	}

	// largest step between the samples which neighbouring tiles share
	float LargestCrack(World& world)
	{
		float largest = 0.0f;

		for (const Entity first : EditorTerrain::GetTiles(*world.document))
			for (const Entity second : EditorTerrain::GetTiles(*world.document))
			{
				const DirectX::XMFLOAT3 a = EditorTerrain::GetPosition(world.app.scene, first);
				const DirectX::XMFLOAT3 b = EditorTerrain::GetPosition(world.app.scene, second);
				const float size = Tile(world, first).size;

				if (b.z == a.z && b.x == a.x + size)
					largest = (std::max)(largest, TerrainEdges::GetEdgeDifference(Tile(world, first), TerrainEdge::HighX, Tile(world, second)));
				else if (b.x == a.x && b.z == a.z + size)
					largest = (std::max)(largest, TerrainEdges::GetEdgeDifference(Tile(world, first), TerrainEdge::HighZ, Tile(world, second)));
			}

		return largest;
	}

	std::optional<float> PhysicsHeight(World& world, float x, float z)
	{
		const std::optional<PhysicsRaycastHit> hit = world.app.physics->Raycast({ x, 50.0f, z }, { 0.0f, -1.0f, 0.0f }, 200.0f);

		if (!hit)
			return std::nullopt;

		return hit->point.y;
	}

	size_t CountPlants(World& world)
	{
		std::vector<PaintedFoliageSystem::Field> fields;
		PaintedFoliageSystem::Collect(world.app.scene, fields, SIZE_MAX);

		size_t count = 0;

		for (const PaintedFoliageSystem::Field& field : fields)
			count += field.field->instances.size();

		return count;
	}

	EditorTerrainTool MakeTool(TerrainTool kind, float radius = 6.0f)
	{
		EditorTerrainTool tool;
		tool.tool = kind;
		tool.brush.radius = radius;

		return tool;
	}
}

TEST_SUITE("EditorTerrain")
{
	TEST_CASE("terrain lies around the point, has colliders, and undo takes all of it back")
	{
		World world;
		const std::string before = world.Save();

		MakeTerrain(world);

		const std::vector<Entity> tiles = EditorTerrain::GetTiles(*world.document);
		REQUIRE(tiles.size() == 4);
		CHECK(EditorTerrain::GetPosition(world.app.scene, tiles.front()).x == doctest::Approx(-32.0f));
		CHECK(GroundHeight(world, -20.0f, 20.0f) == doctest::Approx(0.0f).epsilon(0.01));
		CHECK(PhysicsHeight(world, 10.0f, 10.0f).value() == doctest::Approx(0.0f).epsilon(0.01));
		CHECK(Tile(world, tiles.front()).layers.size() == 4);

		const std::string made = world.Save();

		world.Frame([&]() { CHECK(world.document->Undo()); });
		world.Frame();
		CHECK(world.Save() == before);
		CHECK_FALSE(PhysicsHeight(world, 10.0f, 10.0f).has_value());

		world.Frame([&]() { CHECK(world.document->Redo()); });
		CHECK(world.Save() == made);

		EditorTerrainOptions options = SmallOptions(1);
		options.hasBody = false;
		world.Frame([&]() { world.document->New(); });
		MakeTerrain(world, options);
		CHECK(world.GetRegistry().Count<PhysicsComponent>() == 0);
	}

	TEST_CASE("a stroke over the corner of four tiles leaves no crack and the collider follows")
	{
		World world;
		MakeTerrain(world);
		const std::string flat = world.Save();

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise);
		Stroke(world, tool, { -3.0f, -2.0f }, { 3.0f, 2.0f }, 1.0f);

		CHECK(world.document->GetHistory().GetUndoCount() == 2);
		CHECK(GroundHeight(world, 0.0f, 0.0f) > 1.0f);
		CHECK(LargestCrack(world) == 0.0f);
		world.Frame();
		CHECK(PhysicsHeight(world, 0.0f, 0.0f).value() == doctest::Approx(GroundHeight(world, 0.0f, 0.0f)).epsilon(0.01));

		const std::string raised = world.Save();

		world.Frame([&]() { CHECK(world.document->Undo()); });
		CHECK(world.Save() == flat);
		world.Frame();
		CHECK(PhysicsHeight(world, 0.0f, 0.0f).value() == doctest::Approx(0.0f).epsilon(0.01));

		world.Frame([&]() { CHECK(world.document->Redo()); });
		CHECK(world.Save() == raised);

		// with Shift down
		Stroke(world, tool, { 10.0f, 10.0f }, { 10.0f, 10.0f }, 0.5f, 60, true);
		CHECK(GroundHeight(world, 10.0f, 10.0f) < -1.0f);

		for (const TerrainTool other : { TerrainTool::Smooth, TerrainTool::Flatten })
		{
			tool.tool = other;
			Stroke(world, tool, { 0.0f, 0.0f }, { 8.0f, 0.0f });
			CHECK(LargestCrack(world) == 0.0f);
		}
	}

	TEST_CASE("flatten takes the height where the stroke starts or the typed one")
	{
		World world;
		MakeTerrain(world, SmallOptions(1));

		EditorTerrainTool tool = MakeTool(TerrainTool::Flatten);
		tool.brush.usesFixedHeight = true;
		tool.brush.fixedHeight = 3.0f;
		tool.brush.strength = 1.0f;
		Stroke(world, tool, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 2.0f);

		CHECK(GroundHeight(world, 0.0f, 0.0f) == doctest::Approx(3.0f).epsilon(0.01));
	}

	TEST_CASE("the frame rate does not change what a stroke does")
	{
		std::vector<std::string> results;

		for (const int rate : { 30, 60, 240 })
		{
			World world;
			MakeTerrain(world);

			EditorTerrainTool tool = MakeTool(TerrainTool::Raise);
			Stroke(world, tool, { -8.0f, -1.0f }, { 8.0f, 1.0f }, 1.0f, rate);

			std::string heights;

			for (const Entity entity : EditorTerrain::GetTiles(*world.document))
				for (const std::uint16_t height : Tile(world, entity).heights)
					heights += std::to_string(height) + ' ';

			results.push_back(std::move(heights));
		}

		CHECK(results[0] == results[1]);
		CHECK(results[1] == results[2]);
	}

	TEST_CASE("paint, holes and plants are undone and done again to the same bytes, in any order")
	{
		World world;
		MakeTerrain(world);

		std::string kind;
		world.Frame([&]() { CHECK(EditorTerrain::AddKind(*world.document, EditorTerrain::MakeGrassKind(), &kind)); });

		const size_t start = world.document->GetHistory().GetUndoCount();
		std::vector<std::string> states = { world.Save() };

		const auto stroke = [&](TerrainTool which, DirectX::XMFLOAT2 at, bool isInverted = false)
			{
				EditorTerrainTool tool = MakeTool(which, 5.0f);
				tool.brush.kind = kind;
				tool.brush.layer = 2;
				Stroke(world, tool, at, { at.x + 4.0f, at.y + 3.0f }, 0.5f, 60, isInverted);
				states.push_back(world.Save());
				CHECK(states.back() != states[states.size() - 2]);
			};

		stroke(TerrainTool::Paint, { -2.0f, -2.0f });
		stroke(TerrainTool::Hole, { -1.0f, 1.0f });
		stroke(TerrainTool::Foliage, { -3.0f, -1.0f });
		stroke(TerrainTool::Raise, { 0.0f, 0.0f });
		stroke(TerrainTool::Hole, { -1.0f, 1.0f }, true);
		stroke(TerrainTool::Foliage, { -2.0f, 0.0f }, true);
		stroke(TerrainTool::Paint, { -1.0f, -1.0f }, true);

		std::mt19937 random(7);
		size_t at = states.size() - 1;

		for (int i = 0; i < 40; i++)
		{
			const bool isUndo = at == states.size() - 1 || (at > 0 && random() % 2 == 0);

			world.Frame([&]() { CHECK((isUndo ? world.document->Undo() : world.document->Redo())); });
			at += isUndo ? -1 : 1;

			CHECK(world.Save() == states[at]);
		}

		CHECK(world.document->GetHistory().GetUndoCount() == start + at);
	}

	TEST_CASE("a hole lets the collider's rays through until it is undone")
	{
		World world;
		MakeTerrain(world);

		EditorTerrainTool tool = MakeTool(TerrainTool::Hole, 3.0f);
		Stroke(world, tool, { 5.0f, 5.0f }, { 5.0f, 5.0f }, 0.1f);
		world.Frame();

		CHECK_FALSE(PhysicsHeight(world, 5.0f, 5.0f).has_value());

		// the brush still finds the ground over the hole
		CHECK(tool.FindGround(*world.document, { { 5.0f, 30.0f, 5.0f }, { 0.0f, -1.0f, 0.0f } }).has_value());

		world.Frame([&]() { world.document->Undo(); });
		world.Frame();
		CHECK(PhysicsHeight(world, 5.0f, 5.0f).has_value());
	}

	TEST_CASE("a cancelled stroke changes nothing and leaves no step")
	{
		World world;
		MakeTerrain(world);
		const std::string flat = world.Save();

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise);
		const ScreenView view = TopView();

		BrushInput input;
		input.point = ToWindow(view, 1.0f, 1.0f);
		input.isPressed = true;
		input.isDown = true;
		world.Frame([&]() { tool.Update(*world.document, view, input); });
		CHECK(tool.IsStroking());

		input.isPressed = false;
		input.isCancelled = true;
		world.Frame([&]() { tool.Update(*world.document, view, input); });

		CHECK_FALSE(tool.IsStroking());
		CHECK(world.Save() == flat);
		CHECK(world.document->GetHistory().GetUndoCount() == 1);
		CHECK_FALSE(world.document->Redo());
	}

	TEST_CASE("a stroke is undone after saving, and after its tile was deleted and brought back")
	{
		World world;
		MakeTerrain(world);
		const std::string flat = world.Save();

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise);
		Stroke(world, tool, { 0.0f, 0.0f }, { 2.0f, 0.0f });
		const std::string raised = world.Save();

		world.Frame([&]()
			{
				world.document->Select(world.GetId(EditorTerrain::GetTiles(*world.document).front()));
				CHECK(world.document->Delete());
			});
		world.Frame();
		CHECK(EditorTerrain::GetTiles(*world.document).size() == 3);

		world.Frame([&]() { world.document->Undo(); });
		world.Frame();
		world.Frame([&]() { world.document->Undo(); });

		CHECK(world.Save() == flat);
		world.Frame([&]() { world.document->Redo(); });
		CHECK(world.Save() == raised);
	}

	TEST_CASE("a tile added beside fits the edges of all around it")
	{
		World world;
		MakeTerrain(world, SmallOptions(1));

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise, 12.0f);
		tool.brush.strength = 1.0f;
		Stroke(world, tool, { 15.0f, -10.0f }, { 15.0f, 15.0f }, 1.0f);

		const auto add = [&](float x, float z, TerrainEdge side)
			{
				world.Frame([&]()
					{
						CHECK(EditorTerrain::AddBeside(*world.document, world.GetId(EditorTerrain::FindTileAt(*world.document, x, z)), side));
					});
				world.Frame();
			};

		add(0.0f, 0.0f, TerrainEdge::HighX);
		add(0.0f, 0.0f, TerrainEdge::HighZ);
		add(32.0f, 0.0f, TerrainEdge::HighZ);

		CHECK(EditorTerrain::GetTiles(*world.document).size() == 4);
		CHECK(LargestCrack(world) < 0.01f);
		CHECK(GroundHeight(world, 16.5f, 10.0f) > 0.5f);
		// fades out to the height of the first tile
		CHECK(GroundHeight(world, 45.0f, 10.0f) == doctest::Approx(0.0f).epsilon(0.01));
		CHECK(PhysicsHeight(world, 45.0f, 45.0f).has_value());

		world.Frame([&]()
			{
				CHECK_FALSE(EditorTerrain::AddBeside(*world.document, world.GetId(EditorTerrain::FindTileAt(*world.document, 0.0f, 0.0f)),
					TerrainEdge::HighX));
			});
	}

	TEST_CASE("layers of the landscape are added, changed, filled by rules and removed")
	{
		World world;
		MakeTerrain(world);

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise, 10.0f);
		tool.brush.strength = 1.0f;
		Stroke(world, tool, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 1.0f);

		const std::string before = world.Save();
		const auto first = [&]() { return world.GetId(EditorTerrain::GetTiles(*world.document).front()); };

		TerrainLayer snow{ "Snow" };
		world.Frame([&]() { CHECK(EditorTerrain::AddLayer(*world.document, first(), snow)); });

		for (const Entity entity : EditorTerrain::GetTiles(*world.document))
			CHECK(Tile(world, entity).layers.size() == 5);

		snow.tint = { 0.9f, 0.9f, 1.0f };
		world.Frame([&]() { CHECK(EditorTerrain::ChangeLayer(*world.document, first(), 4, snow)); });

		EditorFillRule rule;
		rule.minHeight = 4.0f;
		rule.blend = 0.5f;
		world.Frame([&]() { CHECK(EditorTerrain::FillLayer(*world.document, first(), 4, rule)); });

		const Entity tile = EditorTerrain::FindTileAt(*world.document, 1.0f, 1.0f);
		CHECK(TerrainQueries::GetStrongestLayer(Tile(world, tile), 1.0f, 1.0f).value() == 4);
		CHECK(TerrainQueries::GetStrongestLayer(Tile(world, tile), 30.0f, 30.0f).value() == 0);
		// the ground stays, so does the collider
		world.Frame();
		CHECK(PhysicsHeight(world, 0.0f, 0.0f).value() == doctest::Approx(GroundHeight(world, 0.0f, 0.0f)).epsilon(0.01));

		// strokes after it go on, and are taken back with the layers
		tool.tool = TerrainTool::Raise;
		Stroke(world, tool, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0.2f);
		world.Frame();
		CHECK(PhysicsHeight(world, 0.0f, 0.0f).value() == doctest::Approx(GroundHeight(world, 0.0f, 0.0f)).epsilon(0.01));

		world.Frame([&]() { CHECK(EditorTerrain::RemoveLayer(*world.document, first(), 4)); });
		CHECK(Tile(world, tile).layers.size() == 4);

		for (int i = 0; i < 5; i++)
			world.Frame([&]() { CHECK(world.document->Undo()); });

		CHECK(world.Save() == before);
		world.Frame();
		CHECK(PhysicsHeight(world, 0.0f, 0.0f).value() == doctest::Approx(GroundHeight(world, 0.0f, 0.0f)).epsilon(0.01));
	}

	TEST_CASE("plants grow where they are painted and the rules allow, follow the ground and are loaded from the file")
	{
		World world;
		MakeTerrain(world);
		const std::string bare = world.Save();

		std::string kind;
		world.Frame([&]() { CHECK(EditorTerrain::AddKind(*world.document, EditorTerrain::MakeGrassKind(), &kind)); });
		CHECK(CountPlants(world) == 0);

		EditorTerrainTool tool = MakeTool(TerrainTool::Foliage, 6.0f);
		tool.brush.kind = kind;
		tool.brush.strength = 1.0f;
		Stroke(world, tool, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0.5f);

		const size_t painted = CountPlants(world);
		CHECK(painted > 200);

		// they stand on the ground after it was raised
		EditorTerrainTool raise = MakeTool(TerrainTool::Raise, 10.0f);
		Stroke(world, raise, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0.5f);
		CHECK(CountPlants(world) > 0);

		std::vector<PaintedFoliageSystem::Field> fields;
		PaintedFoliageSystem::Collect(world.app.scene, fields, SIZE_MAX);

		for (const PaintedFoliageSystem::Field& field : fields)
			for (const FoliageInstance& instance : field.field->instances)
				REQUIRE(instance.position.y == doctest::Approx(GroundHeight(world, instance.position.x, instance.position.z)).epsilon(0.001));

		// not on another layer than its own
		EditorTerrainTool paint = MakeTool(TerrainTool::Paint, 10.0f);
		paint.brush.layer = 2;
		paint.brush.strength = 1.0f;
		Stroke(world, paint, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 1.0f);
		CHECK(CountPlants(world) < painted / 10);
		world.Frame([&]() { world.document->Undo(); });

		const std::string saved = world.Save();
		const size_t count = CountPlants(world);

		// as a game loads it
		TestApplication other;
		other.Initialize();
		SceneLoadContext context;
		context.physics = other.physics.get();
		const SceneLoadResult result = SceneFile::LoadFromFile(other.scene, world.folder.path / "save.scene", context);
		CHECK(result.issues.empty());

		std::vector<PaintedFoliageSystem::Field> loaded;
		PaintedFoliageSystem::Collect(other.scene, loaded);

		size_t loadedCount = 0;

		for (const PaintedFoliageSystem::Field& field : loaded)
			loadedCount += field.field->instances.size();

		CHECK(loadedCount == count);

		world.Frame([&]() { CHECK(world.document->Open(world.folder.path / "save.scene")); });
		CHECK(world.Save() == saved);
		CHECK(CountPlants(world) == count);
		CHECK(bare != saved);
	}

	TEST_CASE("kinds of plants are filled, changed and removed, each in one step")
	{
		World world;
		MakeTerrain(world);

		std::string kind, second;
		world.Frame([&]()
			{
				CHECK(EditorTerrain::AddKind(*world.document, EditorTerrain::MakeGrassKind(), &kind));
				CHECK(EditorTerrain::AddKind(*world.document, EditorTerrain::MakeGrassKind(), &second));
			});
		CHECK(kind == "Grass");
		CHECK(second == "Grass 2");

		const std::string empty = world.Save();

		world.Frame([&]() { CHECK(EditorTerrain::FillKind(*world.document, kind, true)); });
		const size_t full = CountPlants(world);
		// 64 by 64 metres of 6 a square metre
		CHECK(full > 22000);
		CHECK(full < 26000);

		FoliagePaintKind changed = *EditorTerrain::GetKinds(*world.document).front();
		changed.density = 1.0f;
		world.Frame([&]() { CHECK(EditorTerrain::ChangeKind(*world.document, kind, changed)); });
		CHECK(CountPlants(world) < full / 4);

		world.Frame([&]() { CHECK(EditorTerrain::RemoveKind(*world.document, kind)); });
		CHECK(CountPlants(world) == 0);
		CHECK(EditorTerrain::GetKinds(*world.document).size() == 1);

		for (int i = 0; i < 3; i++)
			world.Frame([&]() { CHECK(world.document->Undo()); });

		CHECK(world.Save() == empty);
	}

	TEST_CASE("changed plants are scattered over several frames until all are there")
	{
		World world;
		EditorTerrainOptions options = SmallOptions();
		options.size = 128.0f;
		MakeTerrain(world, options);

		std::string kind;
		world.Frame([&]() { CHECK(EditorTerrain::AddKind(*world.document, EditorTerrain::MakeFlowerKind(), &kind)); });
		CHECK(CountPlants(world) == 0);

		world.Frame([&]() { CHECK(EditorTerrain::FillKind(*world.document, kind, true)); });

		const auto count = [&]()
			{
				std::vector<PaintedFoliageSystem::Field> fields;
				PaintedFoliageSystem::Collect(world.app.scene, fields);

				size_t result = 0;

				for (const PaintedFoliageSystem::Field& field : fields)
					result += field.field->instances.size();

				return result;
			};

		// 4 tiles of 16 squares, 4 of each in a call
		const size_t first = count();
		CHECK(first > 0);

		for (int i = 0; i < 2; i++)
			count();

		const size_t all = count();
		CHECK(all > first * 3);
		CHECK(count() == all);
		CHECK(CountPlants(world) == all);
	}

	TEST_CASE("what stands on the ground goes with it while sculpting, in the same step")
	{
		World world;
		MakeTerrain(world);

		const std::uint64_t standing = world.Create("standing", { 1.0f, 0.0f, 0.0f });
		const std::uint64_t flying = world.Create("flying", { -1.0f, 5.0f, 0.0f });
		const std::string before = world.Save();

		EditorTerrainTool tool = MakeTool(TerrainTool::Raise);
		tool.brush.movesObjects = true;
		Stroke(world, tool, { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0.5f);

		const auto height = [&](std::uint64_t id) { return world.GetRegistry().Get<TransformComponent>(world.Find(id)).GetPosition().y; };

		CHECK(height(standing) > 1.0f);
		CHECK(height(standing) == doctest::Approx(GroundHeight(world, 1.0f, 0.0f)).epsilon(0.001));
		CHECK(height(flying) == 5.0f);

		world.Frame([&]() { CHECK(world.document->Undo()); });
		CHECK(world.Save() == before);
	}

	TEST_CASE("differences of tiles are packed and unpacked")
	{
		std::mt19937 random(3);

		for (const int sparse : { 1, 3, 100 })
		{
			std::vector<std::uint8_t> values(5000);

			for (std::uint8_t& value : values)
				value = random() % static_cast<unsigned int>(sparse) == 0 ? static_cast<std::uint8_t>(random()) : std::uint8_t{ 0 };

			const std::vector<std::uint8_t> packed = EditorTerrainDelta::Pack(values);
			CHECK(EditorTerrainDelta::Unpack(packed, values.size()) == values);

			if (sparse == 100)
				CHECK(packed.size() < values.size() / 10);
		}
	}

	// run with --no-skip: sizes, saving and brush times of scenes with 1, 4 and 16 tiles
	TEST_CASE("measurement of terrain scenes" * doctest::skip())
	{
		for (const std::uint32_t side : { 1u, 2u, 4u })
		{
			World world;
			EditorTerrainOptions options;
			options.tilesX = side;
			options.tilesZ = side;
			MakeTerrain(world, options);

			world.Frame([&]()
				{
					EditorTerrain::AddKind(*world.document, EditorTerrain::MakeGrassKind());
					EditorTerrain::AddKind(*world.document, EditorTerrain::MakePineKind());
				});

			const auto milliseconds = [](const std::function<void()>& function)
				{
					const auto start = std::chrono::steady_clock::now();
					function();

					return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				};

			const auto report = [&](const char* state)
				{
					size_t size = 0;
					double serialize = 0.0;

					world.Frame([&]()
						{
							for (int i = 0; i < 5; i++)
								serialize += milliseconds([&]() { size = world.document->Serialize().data.size(); });
						});

					const double save = milliseconds([&]() { world.Save(); });

					MESSAGE(side * side, " tiles ", state, ": ", size / 1024, " KB, autosave serializes ", serialize / 5.0, " ms, save with its frame ", save, " ms");
				};

			report("flat");

			// each tile has content of its own and grass and pines everywhere
			world.Frame([&]()
				{
					for (const Entity entity : EditorTerrain::GetTiles(*world.document))
					{
						const std::vector<float> heights(4, 1.0f);
						TerrainEditing::SetHeights(world.app.scene, entity, { 0, 0, 2, 2 }, heights);
					}

					EditorTerrain::FillKind(*world.document, "Grass", true);
					EditorTerrain::FillKind(*world.document, "Pine", true);
				});

			report("sculpted, plants everywhere");

			double scatter = 0.0;
			size_t plants = 0;
			scatter = milliseconds([&]() { plants = CountPlants(world); });
			MESSAGE(side * side, " tiles: ", plants, " plants scattered in ", scatter, " ms");

			for (const TerrainTool kind : { TerrainTool::Raise, TerrainTool::Smooth, TerrainTool::Paint, TerrainTool::Foliage })
			{
				EditorTerrainTool tool = MakeTool(kind, EditorBrushSettings::maxRadius);
				tool.brush.kind = "Grass";
				tool.tool = kind;

				const ScreenView view = TopView();
				BrushInput input;
				input.point = ToWindow(view, 0.0f, 0.0f);
				input.isDown = true;
				input.isPressed = true;
				input.isInverted = kind == TerrainTool::Foliage;
				input.deltaTime = 1.0f / 60.0f;

				double first = 0.0, dabs = 0.0, collect = 0.0, finish = 0.0;

				world.Frame([&]() { first = milliseconds([&]() { tool.Update(*world.document, view, input); }); });
				input.isPressed = false;

				for (int i = 0; i < 30; i++)
				{
					world.Frame([&]() { dabs += milliseconds([&]() { tool.Update(*world.document, view, input); }); });

					std::vector<PaintedFoliageSystem::Field> fields;
					collect += milliseconds([&]() { PaintedFoliageSystem::Collect(world.app.scene, fields); });
				}

				input.isDown = false;
				world.Frame([&]() { finish = milliseconds([&]() { tool.Update(*world.document, view, input); }); });

				MESSAGE(side * side, " tiles, tool ", static_cast<int>(kind), " of 100 m: first dab ", first, " ms, later ", dabs / 30.0,
					" ms, plants per frame ", collect / 30.0, " ms, end of stroke ", finish, " ms, history ", world.document->GetHistory().GetSize() / 1024, " KB");
			}
		}
	}
}
