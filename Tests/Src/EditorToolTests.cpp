// object tree, inspector, rotations, viewport and project folder of the editor
#include "EditorTestTools.h"

#include "EditorInspection.h"
#include "EditorProject.h"
#include "EditorRotation.h"
#include "EditorTree.h"
#include "EditorViewport.h"

#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

using EditorTest::World;

namespace
{
	const std::string thing = "EditorTestThing";

	std::vector<std::string> GetNames(World& world, const std::vector<EditorTree::Row>& rows)
	{
		std::vector<std::string> names;

		for (const EditorTree::Row& row : rows)
			names.push_back(std::string(row.depth, '-') + world.app.scene.GetDisplayName(row.entity));

		return names;
	}

	const EditorField* FindField(const std::vector<EditorComponentView>& views, const std::string& component, const std::string& path)
	{
		for (const EditorComponentView& view : views)
			if (view.component.name == component)
				for (const EditorField& field : view.fields)
					if (field.field.path == path)
						return &field;

		return nullptr;
	}
}

TEST_SUITE("EditorTools")
{
	TEST_CASE("the tree shows what is open and what the search matches")
	{
		World world;
		const std::uint64_t house = world.Create("House");
		const std::uint64_t door = world.Create("Door");
		const std::uint64_t handle = world.Create("Handle");

		world.Frame([&]()
			{
				world.document->Reparent({ door }, house);
				world.document->Reparent({ handle }, door);
			});

		EditorTree tree;

		// without the camera of the viewport
		CHECK(GetNames(world, tree.Update(*world.document)) == std::vector<std::string>{ "Camera", "Sun", "House" });

		tree.SetOpen(house, true);
		CHECK(GetNames(world, tree.Update(*world.document)) == std::vector<std::string>{ "Camera", "Sun", "House", "-Door" });

		tree.SetSearch("handle");
		const std::vector<EditorTree::Row>& rows = tree.Update(*world.document);
		CHECK(GetNames(world, rows) == std::vector<std::string>{ "House", "-Door", "--Handle" });
		CHECK_FALSE(rows.front().isMatch);
		CHECK(rows.back().isMatch);

		tree.SetSearch("");
		tree.Reveal(world.app.scene, world.Find(handle));
		CHECK(tree.Update(*world.document).size() == 5);

		world.Frame([&]() { world.document->Rename(handle, "Knob"); });
		CHECK(GetNames(world, tree.Update(*world.document)).back() == "--Knob");

		world.Frame([&]()
			{
				world.document->Select(house);
				world.document->Delete();

				// before the scene removed them
				CHECK(tree.Update(*world.document).size() == 2);
			});
	}

	TEST_CASE("the rows of many entities are made only after a change")
	{
		World world;

		world.Frame([&]()
			{
				for (int i = 0; i < 10000; i++)
					world.app.scene.CreateEntity("Crate");
			});

		EditorTree tree;

		CHECK(tree.Update(*world.document).size() == 10002);

		for (int frame = 0; frame < 3; frame++)
		{
			world.Frame();
			tree.Update(*world.document);
		}

		CHECK(tree.GetBuildCount() == 1);
	}

	TEST_CASE("rotations come back as the same angles")
	{
		for (const DirectX::XMFLOAT3 degrees : { DirectX::XMFLOAT3{ 10.0f, 20.0f, 30.0f }, DirectX::XMFLOAT3{ -60.0f, 170.0f, -45.0f },
			DirectX::XMFLOAT3{ 0.0f, 180.0f, 0.0f } })
		{
			const DirectX::XMFLOAT3 result = EditorRotation::ToDegrees(EditorRotation::FromDegrees(degrees), degrees);

			CHECK(result.x == doctest::Approx(degrees.x).epsilon(0.001));
			CHECK(result.y == doctest::Approx(degrees.y).epsilon(0.001));
			CHECK(result.z == doctest::Approx(degrees.z).epsilon(0.001));
		}

		// past 90 degrees of pitch it goes on, and doesn't flip to the other triple
		DirectX::XMFLOAT3 shown = { 85.0f, 0.0f, 0.0f };

		for (float pitch = 86.0f; pitch <= 100.0f; pitch += 1.0f)
		{
			shown = EditorRotation::ToDegrees(EditorRotation::FromDegrees({ pitch, 0.0f, 0.0f }), shown);
			CHECK(shown.x == doctest::Approx(pitch).epsilon(0.002));
			CHECK(std::fabs(shown.y) < 0.1f);
			CHECK(std::fabs(shown.z) < 0.1f);
		}

		// at 90 degrees the same rotation comes out, whatever triple it is
		const DirectX::XMFLOAT4 rotation = EditorRotation::FromDegrees({ 90.0f, 50.0f, 20.0f });
		const DirectX::XMFLOAT3 degrees = EditorRotation::ToDegrees(rotation);
		CHECK(EditorRotation::IsSame(EditorRotation::FromDegrees(degrees), rotation));
		CHECK(degrees.x == doctest::Approx(90.0f).epsilon(0.001));
	}

	TEST_CASE("typed angles stay while the rotation is theirs")
	{
		EditorRotationMemory memory;

		const DirectX::XMFLOAT4 rotation = memory.Enter(1, { 0.0f, 450.0f, 0.0f });
		CHECK(memory.Show(1, rotation).y == 450.0f);

		// changed from outside, such as by an undo
		CHECK(memory.Show(1, EditorRotation::FromDegrees({ 0.0f, 45.0f, 0.0f })).y == doctest::Approx(405.0f));
		CHECK(memory.Show(2, rotation).y == doctest::Approx(90.0f));
	}

	TEST_CASE("fields get the control of their kind, and differences are marked")
	{
		World world;
		const std::uint64_t first = world.Create("First");
		const std::uint64_t second = world.Create("Second");

		world.Frame([&]()
			{
				world.document->SetSelection({ first, second });
				CHECK(world.document->AddComponent(thing));
				world.document->SetCount(thing, "items", 2);
				world.document->Select(second);
				world.document->SetField(thing, "amount", DynamicValue::Make(0.25f));
				world.document->SetSelection({ first, second });
			});

		const std::vector<EditorComponentView> views = InspectSelection(*world.document);
		REQUIRE(views.size() == 2);
		CHECK(views.front().component.name == "Transform");

		CHECK(FindField(views, thing, "tint")->widget == EditorWidget::Color);
		CHECK(FindField(views, thing, "offset")->widget == EditorWidget::Vector);
		CHECK(FindField(views, "Transform", "rotation")->widget == EditorWidget::Rotation);
		CHECK(FindField(views, thing, "mode")->widget == EditorWidget::Choice);
		CHECK(FindField(views, thing, "target")->widget == EditorWidget::EntityPicker);
		CHECK(FindField(views, thing, "modelPath")->assetType == AssetType::Model);

		const EditorField* picture = FindField(views, thing, "picture");
		REQUIRE(picture != nullptr);
		CHECK(picture->widget == EditorWidget::Asset);
		CHECK(picture->assetType == AssetType::Texture);
		CHECK(picture->assetId == "picture.id");
		CHECK_FALSE(picture->isMixed);
		CHECK(FindField(views, thing, "picture.id") == nullptr);

		CHECK(FindField(views, thing, "items")->count == 2);
		CHECK(FindField(views, thing, "items[0]")->summary == "item");
		CHECK(FindField(views, thing, "amount")->isMixed);
		CHECK_FALSE(FindField(views, thing, "mode")->isMixed);
		CHECK(GetStructName(thing, "items[1]") == "EditorTestItem");
		CHECK(GetStructName(thing, "items").empty());

		// one step for both, and the id of the asset is set
		world.Frame([&]() { CHECK(world.document->SetAsset(thing, "picture.id", "", 77, "")); });
		CHECK(world.GetRegistry().Get<EditorTest::Thing>(world.Find(second)).picture.id == 77);
		CHECK_FALSE(FindField(InspectSelection(*world.document), thing, "picture")->isMixed);

		const std::vector<std::string> addable = GetAddableComponents(*world.document);
		CHECK(std::ranges::find(addable, "PointLight") != addable.end());
		CHECK(std::ranges::find(addable, thing) == addable.end());
	}

	TEST_CASE("a click takes the model first and then its part")
	{
		World world;
		const std::uint64_t model = world.Create("Model");
		const std::uint64_t part = world.Create("Part");
		const std::uint64_t box = world.Create("Box");

		world.Frame([&]()
			{
				world.document->Reparent({ part }, model);
				world.GetRegistry().Add<ModelComponent>(world.Find(model));
				world.GetRegistry().Add<ModelComponent>(world.Find(part));
			});

		CHECK(ResolvePick(*world.document, world.Find(part)) == world.Find(model));
		CHECK(ResolvePick(*world.document, world.Find(box)) == world.Find(box));
		CHECK(ResolvePick(*world.document, world.viewCamera).IsNull());

		world.Frame([&]() { world.document->Select(model); });
		CHECK(ResolvePick(*world.document, world.Find(part)) == world.Find(part));

		world.Frame([&]() { world.document->Select(box); });
		CHECK(ResolvePick(*world.document, world.Find(part)) == world.Find(model));
	}

	TEST_CASE("looking at the selection shows all of it")
	{
		World world;
		const std::uint64_t first = world.Create("First", { -3.0f, 0.0f, 0.0f });
		const std::uint64_t second = world.Create("Second", { 3.0f, 0.0f, 0.0f });
		const std::vector<Entity> entities = { world.Find(first), world.Find(second) };

		const std::optional<EditorSphere> sphere = GetBoundingSphere(world.app.scene, entities);
		REQUIRE(sphere);
		CHECK(sphere->center.x == doctest::Approx(0.0f));
		CHECK(sphere->radius > 3.0f);

		const DirectX::XMFLOAT3 position = GetViewPosition(*sphere, { 0.0f, 0.0f, 2.0f }, DirectX::XM_PIDIV2);
		CHECK(position.z < -sphere->radius);

		CHECK_FALSE(GetBoundingSphere(world.app.scene, {}));
	}

	TEST_CASE("the folder of a game is found, and its types become one schema")
	{
		EditorTest::Folder folder;
		folder.Write("Game/Assets/AssetList.txt", "");
		folder.Write("Game/Assets/Scenes/Level.scene", "");
		folder.Write("Game/Build/Copy.scene", "");

		EditorTest::RegisterThing();

		TypeSchema items;
		items.AddType(GetType<EditorTest::Item>());
		items.SaveToFile(folder.path / "Game" / "A.types");

		TypeSchema things;
		things.AddType(GetType<EditorTest::Thing>());
		things.AddType(GetType<EditorTest::Item>());
		things.SaveToFile(folder.path / "Game" / "B.types");

		folder.Write("Game/C.types", "damaged");

		CHECK(EditorProjects::FindRoot(folder.path / "Game" / "Assets" / "Scenes" / "Level.scene") == folder.path / "Game");
		CHECK(EditorProjects::FindRoot(folder.path / "Game") == folder.path / "Game");

		const EditorProject project = EditorProjects::Scan(folder.path / "Game");
		CHECK(project.scenes.size() == 1);
		CHECK(project.types.size() == 3);
		CHECK(project.contentFolder.empty());

		std::vector<std::string> issues;
		const TypeSchema schema = EditorProjects::LoadTypes(project, issues);

		// the type in two files and the damaged one
		CHECK(issues.size() == 2);
		CHECK(schema.types.size() == 2);
		schema.Check();

		// what the appended structs refer to moved with them
		const SchemaStruct* type = schema.FindType(thing);
		REQUIRE(type != nullptr);
		CHECK(schema.structs[type->FindField("items")->value.index].name == "EditorTestItem");
		CHECK(schema.enums[type->FindField("mode")->value.index].name == "EditorTestMode");

		CHECK_FALSE(EditorProjects::CheckContent(folder.path).empty());
	}

	TEST_CASE("recent files are remembered, the latest first")
	{
		EditorTest::Folder folder;

		{
			EditorSettings settings(folder.path / "settings");
			CHECK(settings.GetRecent().empty());

			for (int i = 0; i < 12; i++)
				settings.AddRecent(folder.path / std::format("{}.scene", i));

			settings.AddRecent(folder.path / "5.scene");
		}

		const EditorSettings settings(folder.path / "settings");
		REQUIRE(settings.GetRecent().size() == EditorSettings::maxRecent);
		CHECK(settings.GetRecent().front().filename() == "5.scene");
		CHECK(settings.GetRecent()[1].filename() == "11.scene");
	}
}
