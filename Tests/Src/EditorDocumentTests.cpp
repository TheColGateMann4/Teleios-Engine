// the document of the editor: its file, selection and the commands of undo, on a headless application
#include "EditorTestTools.h"

#include "Physics/PhysicsShape.h"
#include "Scene/ComponentAccess.h"
#include "Scene/SceneFile.h"
#include "Scene/Components/DataComponents.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

using EditorTest::World;
using EditorTest::Thing;

namespace
{
	const std::string thing = "EditorTestThing";

	DirectX::XMFLOAT3 GetPosition(World& world, std::uint64_t id)
	{
		return world.GetRegistry().Get<TransformComponent>(world.Find(id)).GetPosition();
	}

	// an entity with the component of the test, selected
	std::uint64_t CreateThing(World& world, const std::string& name)
	{
		const std::uint64_t id = world.Create(name);

		world.Frame([&]()
			{
				world.document->Select(id);
				world.document->AddComponent(thing);
			});

		return id;
	}
}

TEST_SUITE("EditorDocument")
{
	TEST_CASE("a new scene has a camera and a sun, and is not changed")
	{
		World world;

		CHECK_FALSE(world.document->IsModified());
		CHECK(world.document->GetName() == "Untitled");
		CHECK_FALSE(world.app.scene.FindEntity("Camera").IsNull());
		CHECK_FALSE(world.app.scene.FindEntity("Sun").IsNull());
		CHECK_FALSE(world.document->Save());

		world.Frame([&]() { world.document->New(); });

		// names start again
		CHECK_FALSE(world.app.scene.FindEntity("Camera").IsNull());
		CHECK(world.GetRegistry().Count<CameraComponent>() == 2);
	}

	TEST_CASE("the camera of the viewport is not saved and the one of the scene stays active")
	{
		World world;
		const std::string bytes = world.Save();
		REQUIRE_FALSE(bytes.empty());
		CHECK_FALSE(world.document->IsModified());
		CHECK(world.app.scene.GetActiveCamera() == world.viewCamera);

		TestApplication other;
		other.Initialize();
		SceneFile::LoadFromFile(other.scene, world.folder.path / "save.scene");

		CHECK(other.scene.GetRegistry().Count<CameraComponent>() == 1);
		REQUIRE_FALSE(other.scene.GetActiveCamera().IsNull());
		CHECK(other.scene.GetDisplayName(other.scene.GetActiveCamera()) == "Camera");

		// opened and saved again
		world.Frame([&]() { CHECK(world.document->Open(world.folder.path / "save.scene")); });
		CHECK(world.Save() == bytes);
		CHECK(world.document->GetName() == "save.scene");
	}

	TEST_CASE("fields are set, undone and done again")
	{
		World world;
		const std::uint64_t id = CreateThing(world, "Thing");
		const std::string before = world.Save();

		world.Frame([&]()
			{
				CHECK(world.document->SetField(thing, "amount", DynamicValue::Make(5.0f)));
				CHECK(world.document->SetField(thing, "mode", DynamicValue::MakeEnum("Fast")));
				CHECK(world.document->SetField("Transform", "position", DynamicValue::Make(DirectX::XMFLOAT3{ 1.0f, 2.0f, 3.0f })));
				// the same again changes nothing
				CHECK_FALSE(world.document->SetField(thing, "mode", DynamicValue::MakeEnum("Fast")));
			});

		CHECK(world.GetRegistry().Get<Thing>(world.Find(id)).amount == 1.0f); // the limit
		CHECK(world.document->IsModified());

		const std::string after = world.Save();
		CHECK(after != before);
		CHECK_FALSE(world.document->IsModified());

		world.Frame([&]()
			{
				while (world.document->Undo())
				{}
			});

		CHECK(world.document->IsModified());
		CHECK_FALSE(world.GetRegistry().Has<Thing>(world.Find(id)));

		world.Frame([&]()
			{
				while (world.document->Redo())
				{}
			});

		CHECK_FALSE(world.document->IsModified());
		CHECK(world.Save() == after);
		CHECK(GetPosition(world, id).y == 2.0f);
	}

	TEST_CASE("one drag is one step, and other numbers of a vector stay")
	{
		World world;
		const std::uint64_t first = world.Create("First", { 1.0f, 0.0f, 0.0f });
		const std::uint64_t second = world.Create("Second", { 2.0f, 0.0f, 0.0f });
		const size_t steps = world.document->GetHistory().GetUndoCount();

		world.Frame([&]() { world.document->SetSelection({ first, second }); });

		for (float height : { 1.0f, 2.0f, 3.0f })
			world.Frame([&]() { world.document->SetChannels("Transform", "position", { 9.0f, height, 9.0f }, 0b010, 42); });

		CHECK(world.document->GetHistory().GetUndoCount() == steps + 1);
		CHECK(GetPosition(world, first).x == 1.0f);
		CHECK(GetPosition(world, second).x == 2.0f);
		CHECK(GetPosition(world, second).y == 3.0f);

		world.Frame([&]() { world.document->Undo(); });
		CHECK(GetPosition(world, first).y == 0.0f);
		CHECK(GetPosition(world, second).y == 0.0f);
	}

	TEST_CASE("bodies follow within the frame of a change, of its undo and redo")
	{
		World world;
		// numbers which a body gives back with rounding errors
		const std::uint64_t id = world.Create("Crate", { -1.4f, 0.4f, 2.4f });

		world.Frame([&]()
			{
				PhysicsBodyDescription description;
				description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });
				world.GetRegistry().Get<TransformComponent>(world.Find(id)).SetEulerRotation({ 0.1f, 0.3f, -0.2f });
				world.app.scene.AddPhysicsBody(world.Find(id), *world.app.physics, description);
			});

		const std::string before = world.Save();

		// as a scene of a game comes
		world.Frame([&]()
			{
				CHECK(world.document->Open(world.folder.path / "save.scene"));
				world.document->Select(id);
			});

		// all in one frame, without an update which would move the body
		world.Frame([&]()
			{
				CHECK(world.document->SetChannels("Transform", "position", { 0.0f, 4.0f, 0.0f }, 0b010));
				CHECK(world.document->SaveAs(world.folder.path / "moved.scene"));
				CHECK(world.document->Undo());
				CHECK(world.document->SaveAs(world.folder.path / "undone.scene"));
				CHECK(world.document->Redo());
				CHECK(world.document->SaveAs(world.folder.path / "redone.scene"));
				CHECK(world.document->Undo());
			});

		CHECK(EditorTest::Read(world.folder.path / "moved.scene") != before);
		CHECK(EditorTest::Read(world.folder.path / "undone.scene") == before);
		CHECK(EditorTest::Read(world.folder.path / "redone.scene") == EditorTest::Read(world.folder.path / "moved.scene"));
		CHECK(world.Save() == before);
		CHECK(world.GetRegistry().Get<TransformComponent>(world.Find(id)).GetPosition().y == 0.4f);
	}

	TEST_CASE("renaming keeps the names of the scene apart")
	{
		World world;
		const std::uint64_t id = world.Create("Box");
		world.Create("Door");
		const std::string before = world.Save();

		world.Frame([&]()
			{
				CHECK_FALSE(world.document->Rename(id, "Box"));
				CHECK_FALSE(world.document->Rename(id, ""));
				CHECK(world.document->Rename(id, "Door"));
			});

		CHECK(world.app.scene.GetDisplayName(world.Find(id)) == "Door (1)");

		world.Frame([&]() { world.document->Undo(); });
		CHECK(world.app.scene.GetDisplayName(world.Find(id)) == "Box");
		CHECK(world.Save() == before);

		world.Frame([&]() { world.document->Redo(); });
		CHECK(world.app.scene.GetDisplayName(world.Find(id)) == "Door (1)");
	}

	TEST_CASE("a new parent keeps the place in the world, and undo the order of the children")
	{
		World world;
		const std::uint64_t parent = world.Create("Parent", { 10.0f, 0.0f, 0.0f });
		const std::uint64_t first = world.Create("First", { 1.0f, 0.0f, 0.0f });
		const std::uint64_t second = world.Create("Second", { 2.0f, 0.0f, 0.0f });
		const std::uint64_t third = world.Create("Third", { 3.0f, 0.0f, 0.0f });

		world.Frame([&]() { CHECK(world.document->Reparent({ first, second, third }, parent)); });

		CHECK(GetPosition(world, second).x == doctest::Approx(-8.0f));
		const std::string before = world.Save();

		const auto getChildren = [&]()
			{
				std::vector<std::uint64_t> ids;

				for (const Entity child : world.GetRegistry().Get<HierarchyComponent>(world.Find(parent)).children)
					ids.push_back(world.GetId(child));

				return ids;
			};

		// the first two of three, out to the top
		world.Frame([&]() { CHECK(world.document->Reparent({ first, second }, std::nullopt)); });
		CHECK(getChildren() == std::vector{ third });
		CHECK(GetPosition(world, first).x == doctest::Approx(1.0f));

		world.Frame([&]() { world.document->Undo(); });
		CHECK(getChildren() == std::vector{ first, second, third });
		CHECK(world.Save() == before);

		// into itself or below a child
		world.Frame([&]()
			{
				CHECK_FALSE(world.document->Reparent({ parent }, first));
				CHECK_FALSE(world.document->Reparent({ parent }, parent));
			});

		CHECK(world.document->GetIssues().size() == 2);
	}

	TEST_CASE("an entity with a body can't get a parent, which is said")
	{
		World world;
		const std::uint64_t parent = world.Create("Parent");
		const std::uint64_t body = world.Create("Body");

		world.Frame([&]()
			{
				PhysicsBodyDescription description;
				description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 0.5f, 0.5f, 0.5f });
				world.app.scene.AddPhysicsBody(world.Find(body), *world.app.physics, description);
			});

		const std::vector<Entity> entities = { world.Find(body) };
		CHECK(GetReparentProblem(world.app.scene, entities, world.Find(parent)).find("physics body") != std::string::npos);
		CHECK(GetReparentProblem(world.app.scene, entities, Entity()).empty());

		world.Frame([&]() { CHECK_FALSE(world.document->Reparent({ body }, parent)); });
		CHECK(world.document->GetIssues().size() == 1);
	}

	TEST_CASE("components are added and removed, undo brings back their values")
	{
		World world;
		const std::uint64_t id = CreateThing(world, "Thing");

		world.Frame([&]()
			{
				world.document->SetCount(thing, "items", 3);
				world.document->SetField(thing, "items[1].name", DynamicValue::Make(std::string("second")));
			});

		const std::string before = world.Save();

		world.Frame([&]()
			{
				CHECK_FALSE(world.document->AddComponent(thing));
				CHECK(world.document->RemoveComponent(thing));
			});

		CHECK_FALSE(world.GetRegistry().Has<Thing>(world.Find(id)));

		world.Frame([&]() { world.document->Undo(); });
		REQUIRE(world.GetRegistry().Has<Thing>(world.Find(id)));
		CHECK(world.GetRegistry().Get<Thing>(world.Find(id)).items.at(1).name == "second");
		CHECK(world.Save() == before);

		// an element out of the middle
		world.Frame([&]() { CHECK(world.document->RemoveElement(thing, "items", 0)); });
		REQUIRE(world.GetRegistry().Get<Thing>(world.Find(id)).items.size() == 2);
		CHECK(world.GetRegistry().Get<Thing>(world.Find(id)).items.front().name == "second");

		world.Frame([&]() { world.document->Undo(); });
		CHECK(world.Save() == before);

		// the transform can't be removed
		world.Frame([&]() { CHECK_FALSE(world.document->RemoveComponent("Transform")); });
	}

	TEST_CASE("deleted entities come back with their ids, references and selection")
	{
		World world;
		const std::uint64_t parent = world.Create("Parent");
		const std::uint64_t child = world.Create("Child");
		const std::uint64_t observer = CreateThing(world, "Observer");

		world.Frame([&]()
			{
				world.document->Reparent({ child }, parent);
				world.document->Select(observer);
				world.document->SetField(thing, "target", DynamicValue::Make(world.Find(child)));
			});

		const std::string before = world.Save();

		world.Frame([&]()
			{
				world.document->Select(parent);
				CHECK(world.document->DescribeDeleteLosses().empty());
				CHECK(world.document->Delete());
				CHECK(world.Find(child).IsNull());
				CHECK(world.document->GetSelection().empty());
			});

		CHECK(world.Find(parent).IsNull());

		// after an update of the scene, and in the same frame as a redo
		world.Frame([&]() { CHECK(world.document->Undo()); });

		REQUIRE_FALSE(world.Find(child).IsNull());
		CHECK(world.GetRegistry().Get<Thing>(world.Find(observer)).target == world.Find(child));
		CHECK(world.document->GetSelection() == std::vector{ parent });
		CHECK(world.Save() == before);

		world.Frame([&]()
			{
				CHECK(world.document->Redo());
				CHECK(world.document->Undo());
				CHECK_FALSE(world.Find(child).IsNull());
			});

		CHECK(world.Save() == before);
	}

	TEST_CASE("created entities are selected, and redo brings back the same ones")
	{
		World world;
		std::uint64_t id = 0;

		world.Frame([&]()
			{
				CHECK(world.document->Create([](EditorContext& context)
					{
						const Entity light = EntityFactory::CreatePointLight(context.scene, { 0.0f, 2.0f, 0.0f });

						return std::vector{ light };
					}));

				REQUIRE(world.document->GetSelection().size() == 1);
				id = world.document->GetSelection().front();
			});

		const std::string created = world.Save();

		world.Frame([&]() { world.document->Undo(); });
		CHECK(world.Find(id).IsNull());

		world.Frame([&]() { world.document->Redo(); });
		CHECK_FALSE(world.Find(id).IsNull());
		CHECK(world.Save() == created);
	}

	TEST_CASE("a failed save leaves the old file, and a damaged one gives a new scene")
	{
		World world;
		const std::string bytes = world.Save();
		const std::filesystem::path path = world.folder.path / "save.scene";

		world.Create("Box");

		// a folder is in the way of the temporary file
		std::filesystem::create_directories(world.folder.path / "save.scene.saving" / "taken");

		world.Frame([&]() { CHECK_FALSE(world.document->Save()); });
		CHECK(EditorTest::Read(path) == bytes);
		CHECK_FALSE(world.document->GetIssues().empty());

		world.folder.Write("broken.scene", "not a scene");

		world.Frame([&]() { CHECK_FALSE(world.document->Open(world.folder.path / "broken.scene")); });
		CHECK(world.document->GetPath().empty());
		CHECK_FALSE(world.document->GetIssues().empty());
		CHECK_FALSE(world.app.scene.FindEntity("Camera").IsNull());
		CHECK(world.app.scene.FindEntity("Box").IsNull());
		CHECK(EditorTest::Read(world.folder.path / "broken.scene") == "not a scene");
	}

	TEST_CASE("components without a type are kept")
	{
		World world;
		const std::uint64_t id = world.Create("Door");

		world.Frame([&]()
			{
				DynamicObject object;
				object.Set("speed", DynamicValue::Make(2.0f));
				world.GetRegistry().Add<DataComponents>(world.Find(id)).components.push_back({ "EditorTestUnknown", object });
			});

		const std::string bytes = world.Save();

		world.Frame([&]() { CHECK(world.document->Open(world.folder.path / "save.scene")); });

		const DataComponents* data = world.GetRegistry().TryGet<DataComponents>(world.Find(id));
		REQUIRE(data != nullptr);
		CHECK(data->Find("EditorTestUnknown") != nullptr);
		CHECK(world.Save() == bytes);
	}
}
