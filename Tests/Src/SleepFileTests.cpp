// sleep of dynamic bodies which is saved with scenes and fragments
#include "Assets/AssetFile.h"
#include "Assets/AssetIndex.h"
#include "Assets/AssetLibrary.h"
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentAccess.h"
#include "Scene/PhysicsBodyEditing.h"
#include "Scene/PhysicsJoints.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneFragment.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Systems/PhysicsSystem.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr float step = 0.02f;

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		Scene scene;

		// found and lost touches which were reported
		int begun = 0;
		int ended = 0;
		int entered = 0;
		int left = 0;

		World()
		{
			physics->SetContactHandler([this](const PhysicsContactEvent& event) { (event.hasBegun ? begun : ended)++; });
			physics->SetTriggerHandler([this](const PhysicsTriggerEvent& event) { (event.hasEntered ? entered : left)++; });
		}

		SceneLoadContext GetContext() const
		{
			SceneLoadContext context;
			context.physics = physics.get();

			return context;
		}

		Registry& GetRegistry()
		{
			return scene.GetRegistry();
		}

		Entity AddBody(const std::string& name, XMFLOAT3 position, XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f },
			PhysicsMotionType motionType = PhysicsMotionType::Dynamic, bool isTrigger = false)
		{
			const Entity entity = scene.CreateEntity(name);
			GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(halfExtents);
			description.motionType = motionType;
			description.isTrigger = isTrigger;
			description.reportsContacts = !isTrigger;

			scene.AddPhysicsBody(entity, *physics, description);

			return entity;
		}

		// in the order of a frame of the application
		void Simulate(int steps)
		{
			for (int i = 0; i < steps; i++)
			{
				scene.MoveBodiesToEntities();
				physics->Update(step, [this](float) { scene.StorePhysicsPoses(); });
				scene.ApplyPhysicsPoses(physics->GetInterpolationAlpha());
				scene.UpdateHeadless();
			}
		}

		// a frame of an application which doesn't simulate, such as an editor
		void Frame()
		{
			scene.MoveBodiesToEntities();
			scene.UpdateHeadless();
		}

		Entity Find(const std::string& name) const
		{
			const Entity entity = scene.FindEntity(name);
			REQUIRE_FALSE(entity.IsNull());

			return entity;
		}

		PhysicsBody& Body(const std::string& name)
		{
			return *GetRegistry().Get<PhysicsComponent>(Find(name)).body;
		}

		float Height(const std::string& name)
		{
			return Body(name).GetPose().position.y;
		}

		void Destroy(const std::string& name)
		{
			scene.DestroyEntity(Find(name));
		}
	};

	std::string Crate(int index)
	{
		return "crate" + std::to_string(index);
	}

	void AddFloor(World& world, PhysicsMotionType motionType = PhysicsMotionType::Static)
	{
		world.AddBody("floor", { 0.0f, -0.5f, 0.0f }, { 5.0f, 0.5f, 5.0f }, motionType);
	}

	void AddStack(World& world, int count, float x = 0.0f, const std::string& prefix = "crate")
	{
		for (int i = 0; i < count; i++)
			world.AddBody(prefix + std::to_string(i), { x, 0.5f + static_cast<float>(i), 0.0f });
	}

	bool IsAsleep(World& world, const std::string& name)
	{
		return world.Body(name).IsSleeping();
	}

	void Settle(World& world)
	{
		// tall stacks take long
		for (int i = 0; i < 60; i++)
		{
			world.Simulate(50);

			bool isAsleep = true;
			world.GetRegistry().ForEach<PhysicsComponent>([&](Entity, const PhysicsComponent& physics) { isAsleep &= physics.body->IsSleeping(); });

			if (isAsleep)
				break;
		}

		world.GetRegistry().ForEach<PhysicsComponent>([](Entity, const PhysicsComponent& physics) { REQUIRE(physics.body->IsSleeping()); });
	}

	// bytes of a settled stack on a floor
	std::vector<std::byte> SaveStack(int count, PhysicsMotionType floor = PhysicsMotionType::Static)
	{
		World world;
		AddFloor(world, floor);
		AddStack(world, count);
		Settle(world);

		return SceneFile::Save(world.scene).data;
	}

	void Load(World& world, const std::vector<std::byte>& data)
	{
		const SceneLoadResult result = SceneFile::Load(world.scene, data, world.GetContext());
		CHECK((result.issues == std::vector<std::string>{}));
	}

	std::vector<std::byte> Save(World& world)
	{
		const SceneSaveResult saved = SceneFile::Save(world.scene);
		CHECK((saved.issues == std::vector<std::string>{}));

		return saved.data;
	}

	bool ContainsText(const std::vector<std::byte>& data, const std::string& text)
	{
		const std::span<const std::byte> bytes = std::as_bytes(std::span(text));

		return std::search(data.begin(), data.end(), bytes.begin(), bytes.end()) != data.end();
	}

	void CheckAsleep(World& world, int count, bool asleep, const std::string& prefix = "crate")
	{
		for (int i = 0; i < count; i++)
		{
			CAPTURE(i);
			CHECK(IsAsleep(world, prefix + std::to_string(i)) == asleep);
		}
	}

	// the crates above the lowest one have nothing to stand on
	void CheckUpperFall(World& world, int count)
	{
		std::vector<float> heights;

		for (int i = 1; i < count; i++)
			heights.push_back(world.Height(Crate(i)));

		world.Simulate(30);

		for (int i = 1; i < count; i++)
		{
			CAPTURE(i);
			CHECK(world.Height(Crate(i)) < heights[static_cast<size_t>(i - 1)] - 0.5f);
		}
	}

	struct Library
	{
		std::filesystem::path folder = std::filesystem::temp_directory_path() / "teleios_sleep_files";
		AssetInfo info;

		Library(const std::vector<std::byte>& data)
		{
			std::filesystem::create_directories(folder);

			info.id = AssetId(0x72u);
			info.type = AssetType::Scene;
			info.path = "Assets/Scenes/sleep.scene";
			info.fileName = info.id.ToString();

			AssetFile::Write(folder / info.fileName, info.type, SceneFile::version, data);
			AssetIndex::Save(folder, std::vector<AssetInfo>{ info });
		}

		~Library()
		{
			std::filesystem::remove_all(folder);
		}
	};

	// loads group by group, with physics steps between
	void LoadInSteps(World& world, const std::vector<std::byte>& data, const std::function<void(int)>& between = {})
	{
		const Library files(data);
		const AssetLibrary library(files.folder);

		SceneLoadContext context = world.GetContext();
		context.assets = &library;

		const std::unique_ptr<SceneCreation> creation = SceneCreation::FromAsset(world.scene, files.info.id, context);
		int steps = 0;

		while (!creation->Step(0.0))
		{
			if (between)
				between(steps);

			world.Simulate(3);
			steps++;
		}

		CHECK(steps > 0);
		CHECK((creation->GetResult().issues == std::vector<std::string>{}));
	}
}

TEST_SUITE("Sleep files")
{
	TEST_CASE("A loaded sleeping stack wakes when its lowest crate is destroyed")
	{
		const std::vector<std::byte> data = SaveStack(4);

		World world;
		Load(world, data);
		CheckAsleep(world, 4, true);
		world.Simulate(20);
		CheckAsleep(world, 4, true);

		world.Destroy(Crate(0));
		world.Simulate(1);

		CheckUpperFall(world, 4);
	}

	TEST_CASE("A loaded sleeping stack wakes when the static floor is destroyed")
	{
		const std::vector<std::byte> data = SaveStack(4);

		World world;
		Load(world, data);
		world.Simulate(20);

		world.Destroy("floor");
		world.Simulate(1);

		CheckUpperFall(world, 4);
		CHECK(world.Height(Crate(0)) < 0.0f);
	}

	TEST_CASE("A loaded sleeping stack wakes when its kinematic support moves away")
	{
		const std::vector<std::byte> data = SaveStack(4, PhysicsMotionType::Kinematic);

		World world;
		Load(world, data);
		world.Simulate(20);
		CheckAsleep(world, 4, true);

		world.Body("floor").SetKinematicTarget({ 40.0f, -0.5f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		world.Simulate(1);

		CheckUpperFall(world, 4);
		CHECK(world.Height(Crate(0)) < 0.4f);
	}

	TEST_CASE("A support which goes before the first step leaves nothing hanging")
	{
		const std::vector<std::byte> data = SaveStack(4);

		for (const std::string& removed : { Crate(0), std::string("floor") })
		{
			CAPTURE(removed);

			World world;
			Load(world, data);
			world.Destroy(removed);
			world.Frame();
			world.Simulate(1);

			CheckUpperFall(world, 4);
		}
	}

	TEST_CASE("A loaded sleeping stack stays exactly where it was saved")
	{
		for (const int count : { 1, 4, 7 })
		{
			CAPTURE(count);
			const std::vector<std::byte> data = SaveStack(count);
			CHECK(ContainsText(data, "PhysicsSleep"));

			World world;
			Load(world, data);
			CheckAsleep(world, count, true);

			// also before any step, which an editor doesn't do
			world.Frame();
			CHECK((Save(world) == data));

			for (const int steps : { 1, 9, 90 })
			{
				CAPTURE(steps);
				world.Simulate(steps);

				CheckAsleep(world, count, true);
				CHECK((Save(world) == data));
			}
		}
	}

	TEST_CASE("Many sleeping stacks and a pyramid stay asleep")
	{
		World source;
		AddFloor(source);

		for (int stack = 0; stack < 4; stack++)
			AddStack(source, 6, -4.0f + 1.1f * static_cast<float>(stack), "stack" + std::to_string(stack) + "_");

		for (int row = 0; row < 4; row++)
			for (int i = 0; i < 4 - row; i++)
				source.AddBody("pyramid" + std::to_string(row) + "_" + std::to_string(i), { 1.0f + 1.01f * static_cast<float>(i) + 0.505f * static_cast<float>(row), 0.5f + static_cast<float>(row), 2.0f });

		Settle(source);
		const std::vector<std::byte> data = Save(source);

		World world;
		Load(world, data);
		world.Simulate(100);

		world.GetRegistry().ForEach<PhysicsComponent>([](Entity, const PhysicsComponent& physics) { CHECK(physics.body->IsSleeping()); });
		CHECK((Save(world) == data));
	}

	TEST_CASE("Awake, kinematic and static bodies have no sleep in the file")
	{
		World source;
		AddFloor(source);
		source.AddBody("platform", { 3.0f, 1.0f, 0.0f }, { 0.5f, 0.1f, 0.5f }, PhysicsMotionType::Kinematic);
		source.AddBody("ball", { 0.0f, 3.0f, 0.0f });

		const std::vector<std::byte> data = Save(source);
		CHECK_FALSE(ContainsText(data, "PhysicsSleep"));

		World world;
		Load(world, data);
		CHECK_FALSE(IsAsleep(world, "ball"));
		CHECK((Save(world) == data));
		world.Simulate(10);
		CHECK(world.Height("ball") < 3.0f);
	}

	TEST_CASE("Sleep is no component which an editor lists")
	{
		const std::vector<std::byte> data = SaveStack(1);

		World world;
		Load(world, data);

		for (const ComponentAccess::Component& component : ComponentAccess::GetComponents(world.scene, world.Find(Crate(0))))
			CHECK(component.name != "PhysicsSleep");

		const std::vector<std::string> addable = ComponentAccess::GetAddable(world.scene, world.Find(Crate(0)));
		CHECK(std::ranges::find(addable, "PhysicsSleep") == addable.end());
	}

	TEST_CASE("A sleeping body which nothing holds falls")
	{
		World source;
		AddFloor(source);
		AddStack(source, 2);
		// side by side, they touch each other
		source.AddBody("left", { 3.0f, 0.5f, 0.0f });
		source.AddBody("right", { 4.0f, 0.5f, 0.0f });
		Settle(source);

		// as in an editor, which saves without a step
		World editor;
		Load(editor, Save(source));
		editor.Destroy("floor");
		editor.Frame();
		const std::vector<std::byte> data = Save(editor);
		CHECK(ContainsText(data, "PhysicsSleep"));

		World world;
		Load(world, data);
		world.Simulate(30);

		CHECK(world.Height(Crate(0)) < -0.5f);
		CHECK(world.Height(Crate(1)) < 0.5f);
		CHECK(world.Height("left") < -0.5f);
		CHECK(world.Height("right") < -0.5f);
	}

	TEST_CASE("A sleeping body which only tips over falls")
	{
		World source;
		AddFloor(source);
		// a crate which rests on a post with its middle, and one which is almost half beyond the edge of a table
		source.AddBody("table", { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.5f }, PhysicsMotionType::Static);
		source.AddBody("step", { 1.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.5f }, PhysicsMotionType::Static);
		source.AddBody("crate", { 0.55f, 2.5f, 0.0f });
		// a plank on two supports
		source.AddBody("first", { -3.0f, 0.5f, 3.0f }, { 0.2f, 0.5f, 0.5f }, PhysicsMotionType::Static);
		source.AddBody("second", { 0.0f, 0.5f, 3.0f }, { 0.2f, 0.5f, 0.5f }, PhysicsMotionType::Static);
		source.AddBody("plank", { -1.5f, 1.1f, 3.0f }, { 1.7f, 0.1f, 0.4f });
		Settle(source);

		World editor;
		Load(editor, Save(source));

		SUBCASE("the other support is destroyed")
		{
			editor.Destroy("step");
			editor.Destroy("second");
		}
		SUBCASE("the other support is moved away")
		{
			PhysicsBodyEditing::Move(editor.scene, editor.Find("step"), { 20.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			PhysicsBodyEditing::Move(editor.scene, editor.Find("second"), { 20.0f, 0.5f, 3.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		}

		editor.Frame();
		const std::vector<std::byte> data = Save(editor);

		World world;
		Load(world, data);
		world.Simulate(150);

		CHECK(world.Height("crate") < 2.0f);
		CHECK(world.Height("plank") < 0.8f);
	}

	TEST_CASE("A push in the frame of the load wakes")
	{
		const std::vector<std::byte> data = SaveStack(3);

		const std::vector<std::pair<const char*, std::function<void(PhysicsBody&)>>> pushes = {
			{ "impulse", [](PhysicsBody& body) { body.AddImpulse({ 5000.0f, 0.0f, 0.0f }); } },
			{ "force", [](PhysicsBody& body) { body.AddForce({ 200000.0f, 0.0f, 0.0f }); } },
			{ "velocity", [](PhysicsBody& body) { body.SetLinearVelocity({ 5.0f, 0.0f, 0.0f }); } },
			{ "pose", [](PhysicsBody& body) { body.SetPose({ 3.0f, 4.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }); } },
			{ "wake", [](PhysicsBody& body) { body.WakeUp(); } } };

		for (const auto& [name, push] : pushes)
		{
			CAPTURE(name);

			World world;
			Load(world, data);

			PhysicsBody& body = world.Body(Crate(2));
			const XMFLOAT3 before = body.GetPose().position;
			push(body);

			CHECK_FALSE(body.IsSleeping());
			world.Simulate(1);
			CHECK_FALSE(body.IsSleeping());

			const XMFLOAT3 after = body.GetPose().position;

			if (std::string_view(name) == "pose")
				CHECK(after.x > 2.9f);
			else if (std::string_view(name) != "wake")
				CHECK(after.x > before.x + 0.05f);
		}
	}

	TEST_CASE("What hits a loaded sleeping stack wakes it")
	{
		const std::vector<std::byte> data = SaveStack(3);

		// at once, and after the stack went back to sleep
		for (const int steps : { 0, 20 })
		{
			CAPTURE(steps);

			World world;
			Load(world, data);
			world.Simulate(steps);

			world.AddBody("shot", { -1.05f, 1.5f, 0.0f });
			world.Body("shot").SetLinearVelocity({ 30.0f, 0.0f, 0.0f });
			world.Simulate(30);

			CHECK(world.Body(Crate(1)).GetPose().position.x > 0.3f);
		}
	}

	TEST_CASE("The first steps report the same touches as for a stack which was loaded awake")
	{
		World source;
		AddFloor(source);
		AddStack(source, 3);
		source.AddBody("zone", { 0.0f, 1.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, PhysicsMotionType::Static, true);
		Settle(source);
		const std::vector<std::byte> asleep = Save(source);

		for (int i = 0; i < 3; i++)
			source.Body(Crate(i)).WakeUp();

		const std::vector<std::byte> awake = Save(source);
		CHECK_FALSE(ContainsText(awake, "PhysicsSleep"));

		World expected;
		Load(expected, awake);
		World world;
		Load(world, asleep);

		for (const int steps : { 1, 2, 100 })
		{
			CAPTURE(steps);
			expected.Simulate(steps);
			world.Simulate(steps);

			CHECK(world.begun == expected.begun);
			CHECK(world.ended == expected.ended);
			CHECK(world.entered == expected.entered);
			CHECK(world.left == expected.left);
		}

		CHECK(world.begun == 3);
		CHECK(world.entered == 3);
		CHECK(world.ended == 0);
		CHECK(world.left == 0);

		// sleeping bodies still know that they touch
		// removed at the end of the first of these steps, reported by the second
		world.Destroy(Crate(2));
		world.Simulate(2);
		CHECK(world.ended == 1);
		CHECK(world.left == 1);
	}

	TEST_CASE("A door with a spring sleeps again and one with a running motor never does")
	{
		World source;
		const Entity door = source.AddBody("door", { 0.5f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.05f });
		const Entity wheel = source.AddBody("wheel", { 5.0f, 1.0f, 0.0f });
		const Entity lamp = source.AddBody("lamp", { 9.0f, 2.0f, 0.0f }, { 0.2f, 0.2f, 0.2f });

		PhysicsHingeJointDescription hinge;
		hinge.anchor = { 0.0f, 1.0f, 0.0f };
		PhysicsJoints::Add(source.scene, *source.physics, door, {}, hinge, "hinge").SetSpring(1.2f, 20.0f, 6.0f, 1000.0f);

		hinge.anchor = { 5.0f, 1.0f, 0.0f };
		PhysicsHingeJoint& motor = PhysicsJoints::Add(source.scene, *source.physics, wheel, {}, hinge, "motor");

		// hangs on a spring, which holds it against gravity
		PhysicsDistanceJointDescription rope;
		rope.anchor = { 9.0f, 2.0f, 0.0f };
		rope.anchorB = { 9.0f, 4.0f, 0.0f };
		rope.minDistance = 0.0f;
		rope.maxDistance = 1.0f;
		rope.stiffness = 2000.0f;
		rope.damping = 400.0f;
		PhysicsJoints::Add(source.scene, *source.physics, lamp, {}, rope, "rope");

		source.Simulate(600);
		REQUIRE(IsAsleep(source, "door"));
		REQUIRE(IsAsleep(source, "lamp"));
		motor.SetMotor(0.5f, 100.0f);
		source.Simulate(5);

		const std::vector<std::byte> data = Save(source);

		World world;
		Load(world, data);
		CHECK(IsAsleep(world, "door"));
		CHECK(IsAsleep(world, "lamp"));
		CHECK_FALSE(IsAsleep(world, "wheel"));
		CHECK((Save(world) == data));

		world.Simulate(100);
		CHECK(IsAsleep(world, "door"));
		CHECK(IsAsleep(world, "lamp"));
		CHECK_FALSE(IsAsleep(world, "wheel"));
	}

	TEST_CASE("Prefabs and copies are awake, restored entities sleep")
	{
		World world;
		Load(world, SaveStack(3));

		const std::vector<std::byte> before = Save(world);
		const Entity top = world.Find(Crate(2));

		const PrefabCreateResult made = Prefab::CreateFromEntity(world.scene, top);
		CHECK((made.issues == std::vector<std::string>{}));

		World other;
		const PrefabInstance instance = made.prefab->Instantiate(other.scene, other.GetContext());
		CHECK_FALSE(other.GetRegistry().Get<PhysicsComponent>(instance.root).body->IsSleeping());

		// a prefab made from its instance has the same bytes
		other.GetRegistry().Get<PhysicsComponent>(instance.root).body->WakeUp();
		CHECK((Prefab::CreateFromEntity(other.scene, instance.root).prefab->GetData() == made.prefab->GetData()));
		CHECK_FALSE(ContainsText(made.prefab->GetData(), "PhysicsSleep"));

		const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ top });

		const SceneLoadResult copy = fragment.Duplicate(world.scene, world.GetContext());
		CHECK_FALSE(world.GetRegistry().Get<PhysicsComponent>(copy.roots.front()).body->IsSleeping());
		world.scene.DestroyEntity(copy.roots.front());
		world.Frame();

		world.scene.DestroyEntity(top);
		world.Frame();
		const SceneLoadResult restored = fragment.Restore(world.scene, world.GetContext());
		CHECK((restored.issues == std::vector<std::string>{}));
		CHECK(IsAsleep(world, Crate(2)));
		CHECK((Save(world) == before));
		world.Simulate(50);
		CheckAsleep(world, 3, true);

		SUBCASE("after its support is gone it falls")
		{
			const Entity crate = world.Find(Crate(2));
			const SceneFragment again = SceneFragment::Capture(world.scene, std::vector<Entity>{ crate });
			world.scene.DestroyEntity(crate);
			world.Destroy(Crate(1));
			world.Destroy(Crate(0));
			world.Simulate(1);

			again.Restore(world.scene, world.GetContext());
			const float height = world.Height(Crate(2));
			world.Simulate(30);
			CHECK(world.Height(Crate(2)) < height - 1.0f);
		}
	}

	TEST_CASE("Restoring one of two jointed sleeping bodies keeps both asleep")
	{
		World source;
		AddFloor(source);
		const Entity first = source.AddBody("first", { 0.0f, 0.5f, 0.0f });
		const Entity second = source.AddBody("second", { 1.5f, 0.5f, 0.0f });

		PhysicsBallJointDescription ball;
		ball.anchor = { 0.75f, 0.5f, 0.0f };
		PhysicsJoints::Add(source.scene, *source.physics, first, second, ball, "link");
		Settle(source);

		World world;
		Load(world, Save(source));
		const std::vector<std::byte> before = Save(world);

		for (const char* removed : { "first", "second" })
		{
			CAPTURE(removed);

			const Entity entity = world.Find(removed);
			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ entity });
			world.scene.DestroyEntity(entity);
			world.Frame();
			fragment.Restore(world.scene, world.GetContext());

			CHECK(IsAsleep(world, "first"));
			CHECK(IsAsleep(world, "second"));
			CHECK((Save(world) == before));
		}

		world.Simulate(50);
		CHECK(IsAsleep(world, "first"));
		CHECK(IsAsleep(world, "second"));
	}

	TEST_CASE("A scene which is added to another one keeps the sleep")
	{
		const std::vector<std::byte> data = SaveStack(3);

		World world;
		world.AddBody("other", { 20.0f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }, PhysicsMotionType::Static);
		Load(world, data);

		CheckAsleep(world, 3, true);
		world.Simulate(50);
		CheckAsleep(world, 3, true);
	}

	TEST_CASE("A stack which is loaded in steps sleeps in the end")
	{
		World source;
		AddStack(source, 4);
		// the floor comes last, so the crates have nothing below them for a while
		AddFloor(source);
		AddStack(source, 2, 3.0f, "later");
		Settle(source);
		const std::vector<std::byte> data = Save(source);

		World world;
		LoadInSteps(world, data);

		CheckAsleep(world, 4, true);
		CheckAsleep(world, 2, true, "later");
		const std::vector<std::byte> loaded = Save(world);
		CHECK((loaded == data));

		World expected;
		Load(expected, data);

		for (const int steps : { 1, 99 })
		{
			CAPTURE(steps);
			world.Simulate(steps);

			CheckAsleep(world, 4, true);
			CheckAsleep(world, 2, true, "later");
			CHECK((Save(world) == loaded));

			for (int i = 0; i < 4; i++)
			{
				const PhysicsPose pose = world.Body(Crate(i)).GetPose();
				const PhysicsPose saved = expected.Body(Crate(i)).GetPose();

				CHECK(std::memcmp(&pose, &saved, sizeof(PhysicsPose)) == 0);
			}
		}

		world.Destroy(Crate(0));
		world.Simulate(1);
		CheckUpperFall(world, 4);
	}

	TEST_CASE("A body without gravity which is loaded in steps knows what it touches")
	{
		World source;
		AddStack(source, 1);
		AddFloor(source);
		AddStack(source, 1, 3.0f, "later");
		Settle(source);
		source.Body(Crate(0)).SetGravityEnabled(false);
		source.Body(Crate(0)).PutToSleep();

		World world;
		LoadInSteps(world, Save(source));
		CHECK(IsAsleep(world, Crate(0)));
		world.Simulate(20);
		CHECK(IsAsleep(world, Crate(0)));

		world.Destroy("floor");
		world.Simulate(2);
		CHECK_FALSE(IsAsleep(world, Crate(0)));
	}

	TEST_CASE("A push while a scene is loaded in steps is not taken back")
	{
		World source;
		AddStack(source, 2);
		AddFloor(source);
		AddStack(source, 1, 3.0f, "later");
		Settle(source);

		World world;
		LoadInSteps(world, Save(source), [&](int steps)
			{
				// the floor is not there yet
				if (steps == 0)
					world.Body(Crate(0)).AddImpulse({ 500.0f, 0.0f, 0.0f });
			});

		CHECK(world.Body(Crate(0)).GetPose().position.x > 0.05f);
	}

	TEST_CASE("A stepped load with a sleeping body which nothing holds lets it fall")
	{
		World source;
		AddStack(source, 2);
		AddFloor(source);
		Settle(source);

		World editor;
		Load(editor, Save(source));
		editor.Destroy("floor");
		editor.AddBody("far", { 30.0f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }, PhysicsMotionType::Static);
		editor.Frame();

		World world;
		LoadInSteps(world, Save(editor));
		world.Simulate(30);

		CHECK(world.Height(Crate(0)) < -0.5f);
		CHECK(world.Height(Crate(1)) < 0.5f);
	}

	TEST_CASE("Damaged sleep of a file throws")
	{
		const std::vector<std::byte> data = SaveStack(1);

		for (size_t size = data.size() - 24; size < data.size(); size++)
		{
			CAPTURE(size);

			World world;
			CHECK_THROWS_AS(SceneFile::Load(world.scene, std::span<const std::byte>(data).first(size), world.GetContext()), ErrorHandler::InternalException);
		}
	}

	// timing, run with -tc="Steps after loading many sleeping bodies" --no-skip
	TEST_CASE("Steps after loading many sleeping bodies" * doctest::skip())
	{
		World source;
		source.AddBody("floor", { 0.0f, -0.5f, 0.0f }, { 40.0f, 0.5f, 40.0f }, PhysicsMotionType::Static);

		// 1000 crates in stacks of 5
		for (int stack = 0; stack < 200; stack++)
			for (int i = 0; i < 5; i++)
				source.AddBody(Crate(stack * 5 + i), { -30.0f + 3.0f * static_cast<float>(stack % 20), 0.5f + static_cast<float>(i), -15.0f + 3.0f * static_cast<float>(stack / 20) });

		Settle(source);
		const std::vector<std::byte> asleep = Save(source);

		for (int i = 0; i < 1000; i++)
			source.Body(Crate(i)).WakeUp();

		const std::vector<std::byte> awake = Save(source);

		for (int run = 0; run < 7; run++)
			for (const bool isAsleep : { true, false })
			{
				World world;
				Load(world, isAsleep ? asleep : awake);

				std::string text = isAsleep ? "asleep, ms of steps 1 to 4:" : "awake, ms of steps 1 to 4:";

				for (int i = 0; i < 4; i++)
				{
					const auto start = std::chrono::steady_clock::now();
					world.physics->Update(step, [](float) {});
					text += " " + std::to_string(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
				}

				int count = 0;

				for (int i = 0; i < 1000; i++)
					count += world.Body(Crate(i)).IsSleeping();

				MESSAGE(text << ", sleeping after: " << count);
			}
	}
}
