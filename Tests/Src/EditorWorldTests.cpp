// large worlds in the editor: the world as a document, its regions, and what is shown around the open one
#include "EditorTestTools.h"

#include "EditorAutosave.h"
#include "EditorNeighbours.h"
#include "EditorRegions.h"
#include "EditorWorldDocument.h"

#include "Assets/DataFile.h"
#include "Scene/Material.h"
#include "Scene/PrimitiveMesh.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TerrainLockedComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Terrain/TerrainEditing.h"

#include <doctest/doctest.h>

using EditorTest::World;
using EditorTest::Read;

namespace
{
	constexpr float size = 64.0f;

	Entity AddBox(Scene& scene, const std::string& name, DirectX::XMFLOAT3 position, const std::string& material = "boxMaterial")
	{
		if (!scene.GetMaterialData().contains(material))
			scene.AddMaterialData(material, Material::DescribeColored({ 0.5f, 0.4f, 0.3f }, 0.8f, 0.0f));

		return EntityFactory::CreatePrimitive(scene, material, { .type = PrimitiveType::Box }, position, EntityFactory::noRotation, name);
	}

	Entity AddGround(Scene& scene, DirectX::XMFLOAT3 corner, float height)
	{
		TerrainTileData tile = TerrainTileData::Create(size, 65, -10.0f, 40.0f);

		for (std::uint32_t z = 0; z < tile.heightSamples; z++)
			for (std::uint32_t x = 0; x < tile.heightSamples; x++)
				tile.SetSampleHeight(x, z, height);

		const Entity entity = scene.CreateEntity("Ground");
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(corner);
		scene.AddTerrain(entity, std::make_shared<TerrainTileData>(std::move(tile)));

		return entity;
	}

	// a scene file of a region, with what a game may have in it
	void WriteRegion(const std::filesystem::path& path, int x, int z, float height)
	{
		Scene scene;
		const float left = size * static_cast<float>(x);
		const float low = size * static_cast<float>(z);

		AddGround(scene, { left, 0.0f, low }, height);
		AddBox(scene, "Box", { left + 10.0f, height + 1.0f, low + 10.0f }, std::format("material_{}_{}", x, z));
		EntityFactory::CreateDirectionalLight(scene, { 1.0f, 0.0f, 0.0f });
		EntityFactory::CreateCamera(scene, { left, 10.0f, low });
		scene.GetRegistry().Add<PointLightComponent>(scene.CreateEntity("Lamp"));

		std::filesystem::create_directories(path.parent_path());
		SceneFile::SaveToFile(scene, path);
	}

	// a world with a region 0, 0 which is open in the editor, and an object in it
	struct Fixture
	{
		World editor;
		EditorWorldDocument world;
		std::filesystem::path first;

		Fixture()
		{
			const std::filesystem::path root = editor.folder.path;

			REQUIRE(world.New(root, root / "Assets" / "Worlds" / "island.data", size, {}));
			first = world.MakeScenePath({ 0, 0 });
			WriteRegion(first, 0, 0, 2.0f);
			REQUIRE(world.AddRegion({ 0, 0 }, first));
			editor.Frame([&]() { REQUIRE(editor.document->Open(first)); });
		}

		std::filesystem::path Add(int x, int z, float height)
		{
			const std::filesystem::path path = world.MakeScenePath({ x, z });
			WriteRegion(path, x, z, height);
			REQUIRE(world.AddRegion({ x, z }, path));

			return path;
		}

		void Load(EditorNeighbours& neighbours)
		{
			for (int i = 0; i < 2000 && (i == 0 || neighbours.IsBusy()); i++)
				editor.Frame([&]() { neighbours.Update(); });

			// what was destroyed is gone
			editor.Frame();
			REQUIRE_FALSE(neighbours.IsBusy());
		}
	};
}

TEST_SUITE("EditorWorld")
{
	TEST_CASE("a world is saved, opened again and changed with undo")
	{
		EditorTest::Folder folder;
		const std::filesystem::path file = folder.path / "Assets" / "world.data";

		EditorWorldDocument world;
		REQUIRE(world.New(folder.path, file, 128.0f, { -64.0f, 0.0f }));
		CHECK_FALSE(world.IsModified());
		CHECK_FALSE(world.New(folder.path, file, 128.0f, {}));
		CHECK(world.SetRegionSize(256.0f));

		const std::filesystem::path scene = world.MakeScenePath({ 1, -2 });
		CHECK(scene.filename() == "Region_1_-2.scene");
		CHECK(scene.parent_path() == folder.path / "Assets" / "world");

		EditorRegions::CreateScene(scene, {}, {});
		REQUIRE(world.AddRegion({ 1, -2 }, scene));
		CHECK(world.IsModified());
		CHECK_FALSE(world.AddRegion({ 1, -2 }, scene));
		CHECK_FALSE(world.SetRegionSize(64.0f));
		CHECK_FALSE(world.SetOrigin({ 1.0f, 1.0f }));
		CHECK_FALSE(world.IsMissing({ 1, -2 }));
		CHECK(world.IsMissing({ 0, 0 }));
		CHECK(world.FindRegionOfScene(scene) == WorldRegionCoordinates{ 1, -2 });
		REQUIRE(world.Save());
		CHECK_FALSE(world.IsModified());

		// a file which is there is not overwritten
		CHECK(world.MakeScenePath({ 1, -2 }).filename() == "Region_1_-2_2.scene");

		CHECK(world.RemoveRegion({ 1, -2 }));
		CHECK(std::filesystem::exists(scene));
		CHECK(world.Undo());
		CHECK_FALSE(world.IsModified());
		CHECK(world.Redo());
		CHECK(world.GetDescription().regions.empty());
		CHECK(world.Undo());

		EditorWorldDocument again;
		REQUIRE(again.Open(folder.path, file));
		CHECK(again.GetDescription().regionSize == 256.0f);
		CHECK(again.GetDescription().origin.x == -64.0f);
		CHECK(again.GetScenePath({ 1, -2 }) == scene);
		// the format a game loads
		CHECK(DataFile::ReadSource<WorldDescription>(file).regions.size() == 1);

		std::filesystem::remove(scene);
		CHECK(again.IsMissing({ 1, -2 }));
		CHECK_FALSE(again.Open(folder.path, folder.path / "nothing.data"));
		CHECK(again.IsOpen());

		// nothing is imported yet
		CHECK(again.FindUnimported(folder.path / "Content").size() == 1);
	}

	TEST_CASE("neighbours are shown without a trace in the scene")
	{
		Fixture fixture;
		World& editor = fixture.editor;
		const std::filesystem::path east = fixture.Add(1, 0, 4.0f);
		fixture.Add(0, 1, 2.0f);

		const std::string bytes = editor.Save();
		const SceneNumbering numbering = editor.app.scene.GetNumbering();
		const size_t directional = editor.GetRegistry().Count<DirectionalLightComponent>();
		const size_t lamps = editor.GetRegistry().Count<PointLightComponent>();

		EditorNeighbours neighbours(*editor.document, nullptr);
		neighbours.SetRegions({ { { 1, 0 }, east }, { { 0, 1 }, fixture.world.GetScenePath({ 0, 1 }) } });
		fixture.Load(neighbours);

		CHECK(neighbours.GetShownCount() == 2);
		const std::vector<Entity> shown = neighbours.GetEntities({ 1, 0 });
		// the ground and the box, no light, camera or lamp
		REQUIRE(shown.size() >= 2);

		for (const Entity entity : shown)
		{
			CHECK_FALSE(editor.document->IsListed(entity));
			CHECK_FALSE(editor.GetRegistry().Has<CameraComponent>(entity));
		}

		CHECK(std::ranges::any_of(shown, [&](Entity entity) { return editor.GetRegistry().Has<TerrainLockedComponent>(entity); }));
		CHECK(editor.GetRegistry().Count<DirectionalLightComponent>() == directional);
		CHECK(editor.GetRegistry().Count<PointLightComponent>() == lamps);
		CHECK(editor.app.scene.GetNumbering().nextId == numbering.nextId);
		CHECK(editor.app.scene.GetNumbering().names == numbering.names);
		// a list of materials shows only those of the scene
		CHECK(editor.app.scene.GetMaterialData().contains("material_1_0"));
		CHECK_FALSE(std::ranges::any_of(editor.document->GetMaterials(), [](const MaterialAccess::Info& info) { return info.name == "material_1_0"; }));
		CHECK(std::ranges::any_of(editor.document->GetMaterials(), [](const MaterialAccess::Info& info) { return info.name == "material_0_0"; }));
		CHECK(editor.Save() == bytes);
		CHECK_FALSE(editor.document->IsModified());

		// saved anew, so it is shown anew
		{
			Scene scene;
			AddBox(scene, "Other", { size + 5.0f, 1.0f, 5.0f });
			SceneFile::SaveToFile(scene, east);
		}

		std::filesystem::last_write_time(east, std::filesystem::last_write_time(east) + std::chrono::seconds(5));
		neighbours.CheckFiles();
		fixture.Load(neighbours);
		REQUIRE(neighbours.GetEntities({ 1, 0 }).size() == 1);
		CHECK(editor.app.scene.GetDisplayName(neighbours.GetEntities({ 1, 0 }).front()) == "Other");

		neighbours.SetRegions({});
		editor.Frame([&]() { neighbours.Update(); });
		editor.Frame([&]() { neighbours.Update(); });
		CHECK(neighbours.GetShownCount() == 0);
		CHECK_FALSE(editor.app.scene.GetMaterialData().contains("material_1_0"));
		CHECK(editor.app.scene.GetMaterialData().contains("material_0_0"));
		CHECK(editor.Save() == bytes);

		// a file which can't be read
		EditorTest::Folder folder;
		folder.Write("bad.scene", "no scene");
		neighbours.SetRegions({ { { 1, 0 }, folder.path / "bad.scene" } });
		fixture.Load(neighbours);
		CHECK_FALSE(neighbours.GetProblem({ 1, 0 }).empty());
		neighbours.Clear();
	}

	TEST_CASE("the editor has a sun for a region without one")
	{
		Fixture fixture;
		World& editor = fixture.editor;

		EditorNeighbours neighbours(*editor.document, nullptr);
		neighbours.SetSun(true);
		editor.Frame([&]() { neighbours.Update(); });
		// the region of the test has a sun of its own
		CHECK(editor.GetRegistry().Count<DirectionalLightComponent>() == 1);

		const std::filesystem::path empty = fixture.world.MakeScenePath({ 5, 5 });
		EditorRegions::CreateScene(empty, {}, {});
		editor.Frame([&]() { editor.document->SetBeforeClear([&]() { neighbours.Clear(); }); });
		editor.Frame([&]() { REQUIRE(editor.document->Open(empty)); });
		const std::string bytes = editor.Save();

		editor.Frame([&]() { neighbours.Update(); });
		CHECK(editor.GetRegistry().Count<DirectionalLightComponent>() == 1);
		CHECK(editor.Save() == bytes);

		neighbours.SetSun(false);
		editor.Frame([&]() { neighbours.Update(); });
		editor.Frame();
		CHECK(editor.GetRegistry().Count<DirectionalLightComponent>() == 0);
		editor.document->SetBeforeClear({});
	}

	TEST_CASE("a copy of a region is moved, its source is not changed")
	{
		Fixture fixture;
		const std::string source = Read(fixture.first);
		const std::filesystem::path copy = fixture.world.MakeScenePath({ 2, 3 });

		EditorRegions::CopyScene(fixture.first, copy, { 2 * size, 0.0f, 3 * size }, fixture.editor.document->GetContext());
		CHECK(Read(fixture.first) == source);

		Scene scene;
		SceneFile::LoadFromFile(scene, copy);
		const Entity box = scene.FindEntity("Box");
		REQUIRE_FALSE(box.IsNull());
		CHECK(scene.GetRegistry().Get<TransformComponent>(box).GetPosition().x == doctest::Approx(2 * size + 10.0f));
		CHECK(scene.GetRegistry().Get<TransformComponent>(box).GetPosition().z == doctest::Approx(3 * size + 10.0f));
	}

	TEST_CASE("objects outside are found and moved into the file of their region, with undo")
	{
		Fixture fixture;
		World& editor = fixture.editor;
		const std::filesystem::path east = fixture.Add(1, 0, 2.0f);
		const std::string eastBefore = Read(east);
		const std::string firstBefore = Read(fixture.first);

		std::uint64_t id = 0;
		editor.Frame([&]()
			{
				editor.document->Create([&](EditorContext& context)
					{
						return std::vector<Entity>{ AddBox(context.scene, "Stray", { size + 20.0f, 3.0f, 20.0f }) };
					});
				id = editor.document->GetSelection().front();
			});

		const std::vector<EditorRegions::Outside> outside = EditorRegions::FindOutside(*editor.document, fixture.world.GetDescription(), { 0, 0 });
		REQUIRE(outside.size() == 1);
		CHECK(outside.front().id == id);
		CHECK(outside.front().region == WorldRegionCoordinates{ 1, 0 });

		editor.Frame([&]()
			{
				CHECK(editor.document->Execute(std::make_unique<EditorMoveToRegionCommand>(
					std::vector<EditorMoveToRegionCommand::Target>{ { east, { id } } })));
			});

		CHECK(editor.Find(id).IsNull());
		CHECK_FALSE(editor.document->IsModified());

		const auto has = [](const std::filesystem::path& path, const char* name)
			{
				Scene scene;
				SceneFile::LoadFromFile(scene, path);

				return !scene.FindEntity(name).IsNull();
			};

		CHECK(has(east, "Stray"));
		CHECK(has(east, "Box"));
		CHECK_FALSE(has(fixture.first, "Stray"));

		editor.Frame([&]() { CHECK(editor.document->Undo()); });
		CHECK(Read(east) == eastBefore);
		CHECK_FALSE(editor.Find(id).IsNull());
		CHECK(has(fixture.first, "Stray"));

		editor.Frame([&]() { CHECK(editor.document->Redo()); });
		CHECK(has(east, "Stray"));
		CHECK_FALSE(has(fixture.first, "Stray"));

		// a file which someone else changed since is left alone
		WriteRegion(east, 1, 0, 7.0f);
		const std::string changed = Read(east);
		editor.Frame([&]() { editor.document->Undo(); });
		CHECK(Read(east) == changed);
		CHECK_FALSE(editor.Find(id).IsNull());
		CHECK_FALSE(editor.document->GetIssues().empty());
	}

	TEST_CASE("edges which don't fit the neighbour are found and taken over, brushes leave neighbours alone")
	{
		Fixture fixture;
		World& editor = fixture.editor;
		const std::filesystem::path east = fixture.Add(1, 0, 5.0f);

		EditorNeighbours neighbours(*editor.document, nullptr);
		neighbours.SetRegions({ { { 1, 0 }, east } });
		fixture.Load(neighbours);

		std::vector<EditorRegions::Seam> seams = EditorRegions::FindSeams(*editor.document);
		REQUIRE(seams.size() == 1);
		CHECK(seams.front().edge == TerrainEdge::HighX);
		CHECK(seams.front().isSameGrid);
		CHECK(seams.front().difference == doctest::Approx(3.0f).epsilon(0.01));

		editor.Frame([&]() { CHECK(editor.document->Execute(std::make_unique<EditorTakeEdgeCommand>(*editor.document, seams.front()))); });
		CHECK(EditorRegions::FindSeams(*editor.document).empty());
		editor.Frame([&]() { editor.document->Undo(); });
		CHECK(EditorRegions::FindSeams(*editor.document).size() == 1);

		// a brush over the border
		const auto heightAt = [&](float x) { return *EditorRegions::GetGroundHeight(*editor.document, x, 30.0f); };
		const float theirs = heightAt(size + 2.0f);
		editor.Frame([&]() { TerrainEditing::Raise(editor.app.scene, { { size, 30.0f }, 8.0f }, 1.0f); });
		CHECK(heightAt(size - 2.0f) > 2.1f);
		CHECK(heightAt(size + 2.0f) == doctest::Approx(theirs));

		neighbours.Clear();
	}

	TEST_CASE("the autosave knows the world")
	{
		Fixture fixture;
		EditorTest::Folder folder;
		REQUIRE(fixture.world.Save());
		fixture.Add(3, 3, 1.0f);

		{
			EditorAutosave autosave(folder.path);
			fixture.editor.Frame([&]() { autosave.Write(*fixture.editor.document, fixture.editor.folder.path, &fixture.world); });
		}

		const std::vector<EditorRecovery> found = EditorAutosave::FindRecoveries(folder.path);
		REQUIRE(found.size() == 1);
		CHECK(found.front().world == fixture.world.GetPath());
		CHECK(found.front().losses.empty());
		REQUIRE_FALSE(found.front().worldCopy.empty());

		EditorWorldDocument restored;
		REQUIRE(restored.Restore(fixture.editor.folder.path, found.front().worldCopy, found.front().world));
		CHECK(restored.IsModified());
		CHECK(restored.FindRegion({ 3, 3 }) != nullptr);
	}
}
