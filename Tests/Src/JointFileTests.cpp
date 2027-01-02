// joints of entities which are saved with scenes, prefabs and fragments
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
#include "Scene/Components/PhysicsJointsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/UnsavedComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr float step = 0.02f;
	constexpr float infinity = std::numeric_limits<float>::infinity();

	struct World
	{
		std::unique_ptr<PhysicsWorld> physics = PhysicsWorld::Create();
		Scene scene;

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
			PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
		{
			const Entity entity = scene.CreateEntity(name);
			GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(halfExtents);
			description.motionType = motionType;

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

		const PhysicsJointsComponent* Joints(const std::string& name)
		{
			return GetRegistry().TryGet<PhysicsJointsComponent>(Find(name));
		}

		PhysicsJoint& Joint(const std::string& name, const std::string& joint = {})
		{
			PhysicsJoint* found = PhysicsJoints::Find(scene, Find(name), joint);
			REQUIRE(found != nullptr);

			return *found;
		}
	};

	bool IsSame(const PhysicsJointLimits& first, const PhysicsJointLimits& second)
	{
		return first.lower == second.lower && first.upper == second.upper;
	}

	bool IsSame(const std::optional<PhysicsJointLimits>& first, const std::optional<PhysicsJointLimits>& second)
	{
		return first.has_value() == second.has_value() && (!first || IsSame(*first, *second));
	}

	// exactly
	void CheckSameState(const PhysicsJointState& first, const PhysicsJointState& second)
	{
		CHECK(first.type == second.type);
		CHECK(std::memcmp(&first.frameA, &second.frameA, sizeof(PhysicsPose)) == 0);
		CHECK(std::memcmp(&first.frameB, &second.frameB, sizeof(PhysicsPose)) == 0);
		CHECK(first.bodiesCollide == second.bodiesCollide);
		CHECK(first.breakForce == second.breakForce);
		CHECK(first.breakTorque == second.breakTorque);
		CHECK(IsSame(first.limits, second.limits));
		CHECK((first.swingLimit == second.swingLimit));
		CHECK(IsSame(first.twistLimits, second.twistLimits));
		CHECK(first.swingLimits.has_value() == second.swingLimits.has_value());

		if (first.swingLimits && second.swingLimits)
		{
			CHECK(IsSame(first.swingLimits->y, second.swingLimits->y));
			CHECK(IsSame(first.swingLimits->z, second.swingLimits->z));
		}

		CHECK(first.minDistance == second.minDistance);
		CHECK(first.maxDistance == second.maxDistance);
		CHECK(first.stiffness == second.stiffness);
		CHECK(first.damping == second.damping);
		CHECK(first.drive.type == second.drive.type);
		CHECK(first.drive.target == second.drive.target);
		CHECK(first.drive.stiffness == second.drive.stiffness);
		CHECK(first.drive.damping == second.drive.damping);
		CHECK(first.drive.maxForce == second.drive.maxForce);
		CHECK(first.isBroken == second.isBroken);
	}

	// one entity for each type of joint, each jointed to the world or to a post
	void AddAllTypes(World& world)
	{
		world.AddBody("post", { 0.0f, 5.0f, 0.0f }, { 0.1f, 0.1f, 0.1f }, PhysicsMotionType::Static);
		const Entity post = world.Find("post");

		PhysicsFixedJointDescription fixed;
		fixed.anchor = { 1.0f, 5.0f, 0.0f };
		fixed.breakForce = 5000.0f;
		fixed.breakTorque = 700.0f;
		PhysicsJoints::Add(world.scene, *world.physics, world.AddBody("fixed", { 1.0f, 5.0f, 0.0f }), post, fixed, "weld");

		PhysicsHingeJointDescription hinge;
		hinge.anchor = { 3.0f, 2.0f, 0.0f };
		hinge.axis = { 0.0f, 0.0f, 1.0f };
		hinge.limits = PhysicsJointLimits{ -0.7f, 1.3f };
		hinge.bodiesCollide = true;
		PhysicsHingeJoint& motor = PhysicsJoints::Add(world.scene, *world.physics, world.AddBody("hinge", { 3.5f, 2.0f, 0.0f }), {}, hinge);
		motor.SetMotor(0.3f, 40.0f);

		PhysicsSliderJointDescription slider;
		slider.anchor = { 6.0f, 2.0f, 0.0f };
		slider.axis = { 1.0f, 1.0f, 0.0f };
		slider.limits = PhysicsJointLimits{ -0.5f, 0.5f };
		PhysicsSliderJoint& spring = PhysicsJoints::Add(world.scene, *world.physics, world.AddBody("slider", { 6.0f, 2.0f, 0.0f }), {}, slider);
		spring.SetSpring(0.25f, 120.0f, 8.0f, 900.0f);

		PhysicsBallJointDescription ball;
		ball.anchor = { 9.0f, 3.0f, 0.0f };
		ball.axis = { 0.0f, -1.0f, 0.0f };
		ball.swingAxis = { 0.0f, 0.0f, 1.0f };
		ball.swingLimits = PhysicsSwingLimits{ { -0.2f, 0.9f }, { -0.4f, 0.4f } };
		ball.twistLimits = PhysicsJointLimits{ -0.1f, 0.1f };
		const Entity ballEntity = world.AddBody("ball", { 9.0f, 2.0f, 0.0f });
		PhysicsJoints::Add(world.scene, *world.physics, ballEntity, {}, ball, "knee");

		// a second one of the same entity, with a cone
		PhysicsBallJointDescription cone;
		cone.anchor = { 9.0f, 1.0f, 0.0f };
		cone.swingLimit = 1.2f;
		PhysicsJoints::Add(world.scene, *world.physics, ballEntity, world.AddBody("below", { 9.0f, 0.0f, 0.0f }), cone, "cone");

		PhysicsDistanceJointDescription distance;
		distance.anchor = { 12.0f, 2.0f, 0.0f };
		distance.anchorB = { 12.0f, 5.0f, 0.0f };
		distance.minDistance = 0.5f;
		distance.stiffness = 30.0f;
		distance.damping = 2.0f;
		PhysicsJoints::Add(world.scene, *world.physics, world.AddBody("distance", { 12.0f, 2.0f, 0.0f }), {}, distance, "rope");
	}

	const std::vector<std::pair<std::string, std::string>> allJoints = {
		{ "fixed", "weld" }, { "hinge", "" }, { "slider", "" }, { "ball", "knee" }, { "ball", "cone" }, { "distance", "rope" } };

	Entity AddDoor(World& world, XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f })
	{
		const Entity door = world.AddBody("door", { offset.x + 0.5f, offset.y + 1.0f, offset.z }, { 0.5f, 1.0f, 0.05f });

		PhysicsHingeJointDescription hinge;
		hinge.anchor = { offset.x, offset.y + 1.0f, offset.z };
		hinge.limits = PhysicsJointLimits{ -1.5f, 1.5f };
		PhysicsHingeJoint& joint = PhysicsJoints::Add(world.scene, *world.physics, door, {}, hinge, "hinge");
		joint.SetSpring(1.2f, 20.0f, 6.0f, 1000.0f);

		return door;
	}

	PhysicsHingeJoint& DoorHinge(World& world)
	{
		PhysicsHingeJoint* hinge = PhysicsJoints::FindAs<PhysicsHingeJoint>(world.scene, world.Find("door"), "hinge");
		REQUIRE(hinge != nullptr);

		return *hinge;
	}

	XMFLOAT3 GetPosition(World& world, const std::string& name)
	{
		return world.GetRegistry().Get<PhysicsComponent>(world.Find(name)).body->GetPose().position;
	}

	float Distance(const XMFLOAT3& first, const XMFLOAT3& second)
	{
		const float x = first.x - second.x;
		const float y = first.y - second.y;
		const float z = first.z - second.z;

		return std::sqrt(x * x + y * y + z * z);
	}

	bool Contains(const std::vector<std::string>& issues, const std::string& text)
	{
		return std::ranges::any_of(issues, [&](const std::string& issue) { return issue.find(text) != std::string::npos; });
	}

	bool ContainsText(const std::vector<std::byte>& data, const std::string& text)
	{
		const std::span<const std::byte> bytes = std::as_bytes(std::span(text));

		return std::search(data.begin(), data.end(), bytes.begin(), bytes.end()) != data.end();
	}

	// saves, loads into the empty world without an issue, and saves the same again without a physics step
	std::vector<std::byte> RoundTrip(World& original, World& loaded)
	{
		const SceneSaveResult saved = SceneFile::Save(original.scene);
		CHECK((saved.issues == std::vector<std::string>{}));

		const SceneLoadResult result = SceneFile::Load(loaded.scene, saved.data, loaded.GetContext());
		CHECK((result.issues == std::vector<std::string>{}));
		CHECK((SceneFile::Save(loaded.scene).data == saved.data));

		loaded.Frame();
		CHECK((SceneFile::Save(loaded.scene).data == saved.data));

		return saved.data;
	}

	std::vector<std::byte> SaveWithoutIssues(World& world)
	{
		const SceneSaveResult saved = SceneFile::Save(world.scene);
		CHECK((saved.issues == std::vector<std::string>{}));

		return saved.data;
	}
}

TEST_SUITE("JointFiles")
{
	TEST_CASE("A scene without joints has no trace of them")
	{
		World world;
		const Entity box = world.AddBody("box", { 0.0f, 1.0f, 0.0f });

		CHECK_FALSE(ContainsText(SaveWithoutIssues(world), PhysicsJoints::typeName));

		// also after its only joint was removed
		PhysicsJoints::Add(world.scene, *world.physics, box, {}, PhysicsFixedJointDescription{}, "weld");
		CHECK(ContainsText(SaveWithoutIssues(world), PhysicsJoints::typeName));

		CHECK(PhysicsJoints::Remove(world.scene, box, "weld"));
		CHECK_FALSE(PhysicsJoints::Remove(world.scene, box, "weld"));
		CHECK_FALSE(ContainsText(SaveWithoutIssues(world), PhysicsJoints::typeName));
	}

	TEST_CASE("Every type of joint comes back with the same state and bytes")
	{
		World world;
		AddAllTypes(world);

		World loaded;
		RoundTrip(world, loaded);

		for (const auto& [entity, name] : allJoints)
		{
			CAPTURE(entity);
			CAPTURE(name);

			const PhysicsJoint& joint = loaded.Joint(entity, name);

			CheckSameState(world.Joint(entity, name).GetState(), joint.GetState());
			CHECK(joint.GetUserData() == loaded.Find(entity).ToUserData());
			CHECK(joint.IsAttached());
		}

		CHECK(loaded.Joint("fixed", "weld").GetBodyB() == loaded.GetRegistry().Get<PhysicsComponent>(loaded.Find("post")).body.get());
		CHECK(loaded.Joint("hinge").GetBodyB() == nullptr);

		// both go on alike, through limits, motor and springs
		world.Simulate(60);
		loaded.Simulate(60);

		for (const char* name : { "hinge", "slider", "ball", "below", "distance", "fixed" })
		{
			CAPTURE(std::string(name));
			CHECK(Distance(GetPosition(world, name), GetPosition(loaded, name)) < 0.01f);
		}
	}

	TEST_CASE("The state follows every setter, and the same joint is made from it")
	{
		World world;
		AddAllTypes(world);

		PhysicsHingeJoint& hinge = static_cast<PhysicsHingeJoint&>(world.Joint("hinge"));

		CHECK(hinge.GetState().type == PhysicsJointType::Hinge);
		CHECK(hinge.GetState().limits->upper == 1.3f);
		CHECK(hinge.GetState().drive.type == PhysicsJointDriveType::Motor);
		CHECK(hinge.GetState().drive.target == 0.3f);
		CHECK(hinge.GetState().drive.maxForce == 40.0f);
		CHECK(hinge.GetState().breakForce == infinity);

		hinge.SetLimits(PhysicsJointLimits{ 0.25f, 0.25f });
		CHECK(hinge.GetState().limits->lower == 0.25f);
		CHECK(hinge.GetState().limits->upper == 0.25f);
		hinge.SetLimits(std::nullopt);
		CHECK_FALSE(hinge.GetState().limits);

		hinge.SetSpring(0.5f, 11.0f, 12.0f, 13.0f);
		CHECK(hinge.GetState().drive.type == PhysicsJointDriveType::Spring);
		CHECK(hinge.GetState().drive.target == 0.5f);
		CHECK(hinge.GetState().drive.stiffness == 11.0f);
		CHECK(hinge.GetState().drive.damping == 12.0f);
		CHECK(hinge.GetState().drive.maxForce == 13.0f);
		hinge.StopDrive();
		CHECK(hinge.GetState().drive.type == PhysicsJointDriveType::None);

		PhysicsSliderJoint& slider = static_cast<PhysicsSliderJoint&>(world.Joint("slider"));
		slider.SetLimits(PhysicsJointLimits{ -2.0f, 3.0f });
		slider.SetMotor(-1.5f, 70.0f);
		CHECK(slider.GetState().limits->lower == -2.0f);
		CHECK(slider.GetState().drive.type == PhysicsJointDriveType::Motor);
		CHECK(slider.GetState().drive.target == -1.5f);
		slider.StopDrive();
		CHECK(slider.GetState().drive.type == PhysicsJointDriveType::None);

		PhysicsBallJoint& ball = static_cast<PhysicsBallJoint&>(world.Joint("ball", "knee"));
		CHECK(ball.GetState().swingLimits);
		ball.SetLimits(0.6f, PhysicsJointLimits{ -0.3f, 0.2f });
		CHECK_FALSE(ball.GetState().swingLimits);
		CHECK((ball.GetState().swingLimit == 0.6f));
		CHECK(ball.GetState().twistLimits->upper == 0.2f);

		PhysicsDistanceJoint& rope = static_cast<PhysicsDistanceJoint&>(world.Joint("distance", "rope"));
		CHECK(rope.GetState().maxDistance == infinity);
		rope.SetDistances(1.0f, 4.0f);
		CHECK(rope.GetState().minDistance == 1.0f);
		CHECK(rope.GetState().maxDistance == 4.0f);

		// the setters are saved
		World loaded;
		RoundTrip(world, loaded);

		for (const auto& [entity, name] : allJoints)
		{
			CAPTURE(entity);
			CAPTURE(name);

			const PhysicsJoint& joint = world.Joint(entity, name);
			const PhysicsJointState state = joint.GetState();
			const std::unique_ptr<PhysicsJoint> copy = world.physics->CreateJoint(state, joint.GetBodyA(), joint.GetBodyB(), nullptr);

			CHECK(copy->GetType() == state.type);
			CheckSameState(state, copy->GetState());
		}
	}

	TEST_CASE("Values of a state which can't be used are refused")
	{
		World world;
		AddAllTypes(world);

		const PhysicsJoint& joint = world.Joint("hinge");
		PhysicsBody* body = joint.GetBodyA();
		const float nan = std::numeric_limits<float>::quiet_NaN();

		const auto check = [&](const std::function<void(PhysicsJointState&)>& damage)
			{
				PhysicsJointState state = joint.GetState();
				damage(state);

				CHECK_THROWS_AS(world.physics->CreateJoint(state, body, nullptr, nullptr), ErrorHandler::Exception);
			};

		check([&](PhysicsJointState& state) { state.frameA.position.x = nan; });
		check([&](PhysicsJointState& state) { state.frameB.position.y = infinity; });
		check([&](PhysicsJointState& state) { state.frameA.rotation = { 0.0f, 0.0f, 0.0f, 0.0f }; });
		check([&](PhysicsJointState& state) { state.frameB.rotation.w = nan; });
		check([&](PhysicsJointState& state) { state.breakForce = 0.0f; });
		check([&](PhysicsJointState& state) { state.breakTorque = nan; });
		check([&](PhysicsJointState& state) { state.limits = PhysicsJointLimits{ 1.0f, -1.0f }; });
		check([&](PhysicsJointState& state) { state.limits = PhysicsJointLimits{ -4.0f, 0.0f }; });
		check([&](PhysicsJointState& state) { state.drive.maxForce = -1.0f; });
		check([&](PhysicsJointState& state) { state.drive.target = nan; });
		check([&](PhysicsJointState& state) { state.drive.type = static_cast<PhysicsJointDriveType>(9); });
		check([&](PhysicsJointState& state) { state.type = static_cast<PhysicsJointType>(9); });
		check([&](PhysicsJointState& state) { state.type = PhysicsJointType::Fixed; });
		check([&](PhysicsJointState& state) { state.isBroken = true; });

		CHECK_THROWS_AS(world.physics->CreateJoint(joint.GetState(), nullptr, nullptr, nullptr), ErrorHandler::Exception);
		CHECK_THROWS_AS(world.physics->CreateJoint(joint.GetState(), body, body, nullptr), ErrorHandler::Exception);
		CHECK_THROWS_AS(PhysicsJoints::Add(world.scene, *world.physics, world.scene.CreateEntity("empty"), {}, PhysicsFixedJointDescription{}), ErrorHandler::Exception);
		CHECK_THROWS_AS(PhysicsJoints::Add(world.scene, *world.physics, world.Find("hinge"), world.Find("empty"), PhysicsFixedJointDescription{}), ErrorHandler::Exception);
	}

	TEST_CASE("A door saved half open stays half open and goes on the same")
	{
		World world;
		AddDoor(world);
		world.Simulate(15);

		const float angle = DoorHinge(world).GetAngle();
		CHECK(std::fabs(angle) > 0.2f);
		CHECK(std::fabs(angle) < 1.1f);

		World loaded;
		RoundTrip(world, loaded);

		CHECK(DoorHinge(loaded).GetAngle() == doctest::Approx(angle).epsilon(0.001));
		CHECK(DoorHinge(loaded).GetState().limits->upper == 1.5f);
		CHECK(DoorHinge(loaded).GetState().drive.target == 1.2f);

		world.Simulate(50);
		loaded.Simulate(50);

		CHECK(DoorHinge(loaded).GetAngle() == doctest::Approx(DoorHinge(world).GetAngle()).epsilon(0.02));
		CHECK(Distance(GetPosition(world, "door"), GetPosition(loaded, "door")) < 0.02f);
	}

	TEST_CASE("Chains come back whichever body is first in the file")
	{
		for (const bool isBackwards : { false, true })
		{
			CAPTURE(isBackwards);

			World world;

			// the order of creation is the order in the file
			std::vector<std::string> names = { "first", "second", "third" };

			if (isBackwards)
				std::ranges::reverse(names);

			for (const std::string& name : names)
				world.AddBody(name, { name == "first" ? 1.0f : name == "second" ? 2.0f : 3.0f, 5.0f, 0.0f }, { 0.4f, 0.1f, 0.1f });

			const auto link = [&](const char* name, Entity other, float x)
				{
					PhysicsBallJointDescription ball;
					ball.anchor = { x, 5.0f, 0.0f };
					PhysicsJoints::Add(world.scene, *world.physics, world.Find(name), other, ball, "link");
				};

			link("first", {}, 0.5f);
			link("second", world.Find("first"), 1.5f);
			link("third", world.Find("second"), 2.5f);

			World loaded;
			const std::vector<std::byte> data = RoundTrip(world, loaded);

			CHECK(loaded.Joint("third", "link").GetBodyB() == loaded.GetRegistry().Get<PhysicsComponent>(loaded.Find("second")).body.get());

			// in steps, each of which holds the chain as a whole
			const std::filesystem::path folder = std::filesystem::temp_directory_path() / "teleios_joint_files";
			std::filesystem::create_directories(folder);

			AssetInfo info;
			info.id = AssetId(0x71u);
			info.type = AssetType::Scene;
			info.path = "Assets/Scenes/chain.scene";
			info.fileName = info.id.ToString();

			AssetFile::Write(folder / info.fileName, info.type, SceneFile::version, data);
			AssetIndex::Save(folder, std::vector<AssetInfo>{ info });

			{
				const AssetLibrary library(folder);
				World stepped;
				SceneLoadContext context = stepped.GetContext();
				context.assets = &library;

				const std::unique_ptr<SceneCreation> creation = SceneCreation::FromAsset(stepped.scene, info.id, context);
				int steps = 0;

				while (!creation->Step(0.0))
				{
					steps++;
					stepped.Simulate(1);
				}

				CHECK(steps == 0);
				CHECK((creation->GetResult().issues == std::vector<std::string>{}));
				CHECK(stepped.Joint("second", "link").GetBodyB() == stepped.GetRegistry().Get<PhysicsComponent>(stepped.Find("first")).body.get());
				CHECK(stepped.Joint("third", "link").IsAttached());
				CHECK(stepped.Joint("first", "link").IsAttached());
			}

			std::filesystem::remove_all(folder);
		}
	}

	TEST_CASE("A door of a prefab swings around its hinge wherever it is put")
	{
		World source;
		AddDoor(source);

		const PrefabCreateResult made = Prefab::CreateFromEntity(source.scene, source.Find("door"));
		CHECK((made.issues == std::vector<std::string>{}));

		{
			World world;
			const PrefabInstance instance = made.prefab->Instantiate(world.scene, world.GetContext());
			CHECK((instance.issues == std::vector<std::string>{}));

			CheckSameState(DoorHinge(source).GetState(), static_cast<PhysicsHingeJoint&>(*PhysicsJoints::Find(world.scene, instance.root, "hinge")).GetState());
		}

		World world;

		PrefabPlacement placement;
		placement.position = XMFLOAT3{ 10.0f, 4.0f, -3.0f };
		placement.rotation = XMFLOAT4{ 0.0f, std::sqrt(0.5f), 0.0f, std::sqrt(0.5f) };

		const PrefabInstance instance = made.prefab->Instantiate(world.scene, world.GetContext(), placement);
		CHECK((instance.issues == std::vector<std::string>{}));

		PhysicsHingeJoint* hinge = PhysicsJoints::FindAs<PhysicsHingeJoint>(world.scene, instance.root, "hinge");
		REQUIRE(hinge != nullptr);

		// the door was 0.5 along X from its hinge, turned by a quarter around Y that is along -Z
		const XMFLOAT3 anchor = hinge->GetState().frameB.position;
		CHECK(Distance(anchor, { 10.0f, 4.0f, -2.5f }) < 0.001f);
		CHECK(std::fabs(hinge->GetAngle()) < 0.001f);

		world.Simulate(100);

		const XMFLOAT3 position = world.GetRegistry().Get<PhysicsComponent>(instance.root).body->GetPose().position;

		CHECK(std::fabs(hinge->GetAngle()) > 0.5f);
		CHECK(position.y == doctest::Approx(4.0f).epsilon(0.005));
		CHECK(std::hypot(position.x - anchor.x, position.z - anchor.z) == doctest::Approx(0.5f).epsilon(0.02));
	}

	TEST_CASE("A joint out of a prefab gives an issue and no joint")
	{
		World world;
		const Entity post = world.AddBody("post", { 0.0f, 0.0f, 0.0f }, { 0.1f, 0.1f, 0.1f }, PhysicsMotionType::Static);
		const Entity sign = world.AddBody("sign", { 1.0f, 0.0f, 0.0f });
		PhysicsJoints::Add(world.scene, *world.physics, sign, post, PhysicsHingeJointDescription{}, "hang");

		const PrefabCreateResult made = Prefab::CreateFromEntity(world.scene, sign);
		REQUIRE(made.issues.size() == 1);
		CHECK(Contains(made.issues, "hang"));
		CHECK(Contains(made.issues, "is not saved"));

		World other;
		const PrefabInstance instance = made.prefab->Instantiate(other.scene, other.GetContext());
		CHECK(instance.issues.empty());
		CHECK_FALSE(other.GetRegistry().Has<PhysicsJointsComponent>(instance.root));
		CHECK(other.GetRegistry().Get<PhysicsComponent>(instance.root).body->GetJointCount() == 0);
	}

	TEST_CASE("Joints which can't be saved are reported")
	{
		World world;
		const Entity first = world.AddBody("first", { 0.0f, 0.0f, 0.0f });
		const Entity second = world.AddBody("second", { 2.0f, 0.0f, 0.0f });

		// one of the game: reported once, though it is on two bodies
		PhysicsFixedJointDescription description;
		description.bodyA = world.GetRegistry().Get<PhysicsComponent>(first).body.get();
		description.bodyB = world.GetRegistry().Get<PhysicsComponent>(second).body.get();
		std::unique_ptr<PhysicsJoint> byHand = world.physics->CreateFixedJoint(description);

		SceneSaveResult saved = SceneFile::Save(world.scene);
		REQUIRE(saved.issues.size() == 1);
		CHECK(Contains(saved.issues, "without PhysicsJoints::Add"));

		byHand.reset();

		// where it is body B only, one which is saved is none of these
		PhysicsJoints::Add(world.scene, *world.physics, first, second, PhysicsFixedJointDescription{}, "weld");
		CHECK(SceneFile::Save(world.scene).issues.empty());

		// the other entity is not saved: no joint to the world instead
		world.GetRegistry().Add<UnsavedComponent>(second);

		const auto check = [&](const char* reason)
			{
				saved = SceneFile::Save(world.scene);
				REQUIRE(saved.issues.size() == 1);
				CHECK(Contains(saved.issues, reason));

				World loaded;
				CHECK(SceneFile::Load(loaded.scene, saved.data, loaded.GetContext()).issues.empty());
				CHECK_FALSE(loaded.GetRegistry().Has<PhysicsJointsComponent>(loaded.Find("first")));
			};

		check("is not saved");

		world.scene.DestroyEntity(second);
		check("is gone");
		world.Frame();
		check("is gone");
	}

	TEST_CASE("A broken joint stays broken")
	{
		World world;
		const Entity heavy = world.AddBody("heavy", { 0.0f, 5.0f, 0.0f });

		PhysicsFixedJointDescription description;
		description.anchor = { 0.0f, 5.0f, 0.0f };
		description.breakForce = 1.0f;
		PhysicsJoints::Add(world.scene, *world.physics, heavy, {}, description, "thread");

		world.Simulate(20);
		REQUIRE(world.Joint("heavy", "thread").IsBroken());

		World loaded;
		RoundTrip(world, loaded);

		const PhysicsJointsComponent* joints = loaded.Joints("heavy");
		REQUIRE(joints != nullptr);
		REQUIRE(joints->joints.size() == 1);
		CHECK(joints->joints[0].joint == nullptr);
		CHECK(joints->joints[0].state.isBroken);
		CHECK(joints->joints[0].state.breakForce == 1.0f);
		CHECK(PhysicsJoints::Find(loaded.scene, loaded.Find("heavy"), "thread") == nullptr);
		CHECK(loaded.GetRegistry().Get<PhysicsComponent>(loaded.Find("heavy")).body->GetJointCount() == 0);
	}

	TEST_CASE("A joint whose body is not made is left out")
	{
		World world;
		const Entity other = world.AddBody("other", { 0.0f, 0.0f, 0.0f }, { 0.4375f, 0.4375f, 0.4375f });
		const Entity jointed = world.AddBody("jointed", { 2.0f, 0.0f, 0.0f });
		PhysicsJoints::Add(world.scene, *world.physics, jointed, other, PhysicsFixedJointDescription{}, "weld");

		std::vector<std::byte> data = SaveWithoutIssues(world);

		// the shape of the other body gets a size which is refused
		const float size = 0.4375f;
		const float refused = -0.4375f;
		const std::span<const std::byte> bytes = std::as_bytes(std::span(&size, 1));
		const auto found = std::search(data.begin(), data.end(), bytes.begin(), bytes.end());
		REQUIRE((found != data.end()));
		std::memcpy(&*found, &refused, sizeof(refused));

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, data, loaded.GetContext());

		CHECK(Contains(result.issues, "weld"));
		CHECK(Contains(result.issues, "missing"));
		CHECK_FALSE(loaded.GetRegistry().Has<PhysicsJointsComponent>(loaded.Find("jointed")));

		// a prefab below a parent gets no body
		World source;
		AddDoor(source);
		const PrefabCreateResult made = Prefab::CreateFromEntity(source.scene, source.Find("door"));

		PrefabPlacement placement;
		placement.parent = loaded.scene.CreateEntity("parent");

		const PrefabInstance instance = made.prefab->Instantiate(loaded.scene, loaded.GetContext(), placement);
		CHECK(Contains(instance.issues, "hinge"));
		CHECK_FALSE(loaded.GetRegistry().Has<PhysicsJointsComponent>(instance.root));
	}

	TEST_CASE("Cut off and flipped data of joints never gives half a scene")
	{
		World source;
		const Entity post = source.AddBody("post", { 0.0f, 0.0f, 0.0f }, { 0.1f, 0.1f, 0.1f }, PhysicsMotionType::Static);
		const Entity door = AddDoor(source);
		PhysicsBallJointDescription ball;
		ball.swingLimits = PhysicsSwingLimits{ { -0.5f, 0.5f }, { -0.5f, 0.5f } };
		PhysicsJoints::Add(source.scene, *source.physics, door, post, ball, "ball");

		const std::vector<std::byte> data = SaveWithoutIssues(source);

		World world;

		const auto tryLoad = [&](std::span<const std::byte> damaged)
			{
				bool isLoaded = false;

				try
				{
					const SceneLoadResult result = SceneFile::Load(world.scene, damaged, world.GetContext());
					isLoaded = true;

					world.Simulate(1);
					SceneFile::Save(world.scene);

					for (const Entity entity : result.roots)
						world.scene.DestroyEntity(entity);
				}
				catch (const ErrorHandler::Exception&)
				{
					CHECK_FALSE(isLoaded);
				}

				world.scene.UpdateHeadless();
				REQUIRE(world.GetRegistry().GetEntityCount() == 0);

				return isLoaded;
			};

		for (size_t length = 0; length < data.size(); length++)
		{
			CAPTURE(length);
			CHECK_FALSE(tryLoad(std::span(data).first(length)));
		}

		size_t loadedCount = 0;

		for (size_t i = 0; i < data.size(); i++)
			for (const unsigned int mask : { 0x01u, 0x80u, 0xFFu })
			{
				CAPTURE(i);
				CAPTURE(mask);

				std::vector<std::byte> damaged = data;
				damaged[i] ^= static_cast<std::byte>(mask);

				if (tryLoad(damaged))
					loadedCount++;
			}

		MESSAGE(data.size() << " bytes, " << loadedCount << " of " << 3 * data.size() << " flips gave a scene");
	}

	TEST_CASE("Fragments restore and duplicate joints")
	{
		World world;
		const Entity post = world.AddBody("post", { 0.0f, 3.0f, 0.0f }, { 0.1f, 0.1f, 0.1f }, PhysicsMotionType::Static);
		const Entity sign = world.AddBody("sign", { 0.0f, 2.0f, 0.0f });

		PhysicsHingeJointDescription hinge;
		hinge.anchor = { 0.0f, 3.0f, 0.0f };
		hinge.limits = PhysicsJointLimits{ -1.0f, 1.0f };
		PhysicsJoints::Add(world.scene, *world.physics, sign, post, hinge, "hang");

		const PhysicsJointState state = world.Joint("sign", "hang").GetState();
		const std::vector<std::byte> data = SaveWithoutIssues(world);

		const auto bodyOf = [&](const std::string& name)
			{
				return world.GetRegistry().Get<PhysicsComponent>(world.Find(name)).body.get();
			};

		const auto checkJoint = [&]()
			{
				CHECK(world.Joint("sign", "hang").IsAttached());
				CHECK(world.Joint("sign", "hang").GetBodyA() == bodyOf("sign"));
				CHECK(world.Joint("sign", "hang").GetBodyB() == bodyOf("post"));
				CheckSameState(state, world.Joint("sign", "hang").GetState());
				CHECK(bodyOf("post")->GetJointCount() == 1);
				CHECK((SaveWithoutIssues(world) == data));
			};

		// of the entity which has the joint
		{
			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ world.Find("sign") });
			CHECK(fragment.GetIssues().empty());

			world.scene.DestroyEntity(world.Find("sign"));
			world.Frame();
			CHECK(bodyOf("post")->GetJointCount() == 0);

			CHECK(fragment.Restore(world.scene, world.GetContext()).issues.empty());
			checkJoint();
		}

		// of the other one, twice with the same fragment and once before the scene removed it
		{
			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ world.Find("post") });
			CHECK(fragment.GetIssues().empty());

			for (const bool isRemoved : { true, true, false })
			{
				world.scene.DestroyEntity(world.Find("post"));

				if (isRemoved)
				{
					world.Frame();
					CHECK(PhysicsJoints::Find(world.scene, world.Find("sign"), "hang") != nullptr);
					CHECK_FALSE(world.Joint("sign", "hang").IsAttached());
				}

				CHECK(fragment.Restore(world.scene, world.GetContext()).issues.empty());
				world.Frame();
				checkJoint();
			}
		}

		// a copy has a joint of its own, to the same post
		{
			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ world.Find("sign") });
			const SceneLoadResult copy = fragment.Duplicate(world.scene, world.GetContext());
			CHECK(copy.issues.empty());

			PhysicsJoint* joint = PhysicsJoints::Find(world.scene, copy.roots.front(), "hang");
			REQUIRE(joint != nullptr);
			CHECK(joint != &world.Joint("sign", "hang"));
			CHECK(joint->GetBodyB() == bodyOf("post"));
			CHECK(bodyOf("post")->GetJointCount() == 2);

			world.scene.DestroyEntity(copy.roots.front());
			world.Frame();
			checkJoint();
		}

		// of both, references inside point into the copy
		{
			const SceneFragment fragment = SceneFragment::Capture(world.scene, std::vector<Entity>{ world.Find("sign"), world.Find("post") });
			const SceneLoadResult copy = fragment.Duplicate(world.scene, world.GetContext());
			CHECK(copy.issues.empty());
			REQUIRE(copy.roots.size() == 2);

			// in the order of the ids: post, sign
			PhysicsJoint* joint = PhysicsJoints::Find(world.scene, copy.roots[1], "hang");
			REQUIRE(joint != nullptr);
			CHECK(joint->GetBodyB() == world.GetRegistry().Get<PhysicsComponent>(copy.roots[0]).body.get());
		}
	}

	TEST_CASE("A body which is made again keeps its joints")
	{
		World world;
		world.AddBody("frame", { 0.0f, 3.0f, 0.0f }, { 0.1f, 0.1f, 0.1f }, PhysicsMotionType::Static);
		world.AddBody("swing", { 0.0f, 2.0f, 0.0f });

		PhysicsHingeJointDescription hinge;
		hinge.anchor = { 0.0f, 3.0f, 0.0f };
		PhysicsJoints::Add(world.scene, *world.physics, world.Find("swing"), world.Find("frame"), hinge, "hang");

		const PhysicsJointState state = world.Joint("swing", "hang").GetState();
		const std::vector<std::byte> data = SaveWithoutIssues(world);

		const auto set = [&](const char* name, const char* path, DynamicValue value)
			{
				CHECK(ComponentAccess::Set(world.scene, world.Find(name), "PhysicsBody", path, std::move(value), world.GetContext()).empty());
				world.Frame();
			};

		const auto checkJoint = [&]()
			{
				CHECK(world.Joint("swing", "hang").IsAttached());
				CheckSameState(state, world.Joint("swing", "hang").GetState());
				CHECK(world.GetRegistry().Get<PhysicsComponent>(world.Find("swing")).body->GetJointCount() == 1);
				CHECK(world.GetRegistry().Get<PhysicsComponent>(world.Find("frame")).body->GetJointCount() == 1);
			};

		// friction makes a body again, of body A and of body B
		for (const char* name : { "swing", "frame" })
		{
			const PhysicsBody* before = world.GetRegistry().Get<PhysicsComponent>(world.Find(name)).body.get();
			set(name, "friction", DynamicValue::Make(0.9f));
			CHECK(world.GetRegistry().Get<PhysicsComponent>(world.Find(name)).body.get() != before);
			checkJoint();
			set(name, "friction", DynamicValue::Make(0.6f));
			checkJoint();
		}

		CHECK((SaveWithoutIssues(world) == data));

		// a static body A can't have a joint: it waits, also in a file
		set("swing", "motionType", DynamicValue::MakeEnum("Static"));

		CHECK(PhysicsJoints::Find(world.scene, world.Find("swing"), "hang") == nullptr);
		REQUIRE(world.Joints("swing") != nullptr);
		CheckSameState(state, world.Joints("swing")->joints[0].state);

		const std::vector<std::byte> waiting = SaveWithoutIssues(world);
		CHECK(ContainsText(waiting, PhysicsJoints::typeName));

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, waiting, loaded.GetContext());
		CHECK(result.issues.size() == 1);
		CHECK(Contains(result.issues, "is kept"));
		CHECK((SaveWithoutIssues(loaded) == waiting));

		CHECK(ComponentAccess::Set(loaded.scene, loaded.Find("swing"), "PhysicsBody", "motionType", DynamicValue::MakeEnum("Dynamic"), loaded.GetContext()).empty());
		CHECK(loaded.Joint("swing", "hang").IsAttached());

		set("swing", "motionType", DynamicValue::MakeEnum("Dynamic"));
		checkJoint();
		CHECK((SaveWithoutIssues(world) == data));

		// removed and added again, as undo does it
		const std::vector<std::byte> body = ComponentAccess::Save(world.scene, world.Find("frame"), "PhysicsBody");
		ComponentAccess::Remove(world.scene, world.Find("frame"), "PhysicsBody", world.GetContext());
		CHECK_FALSE(world.Joint("swing", "hang").IsAttached());
		CHECK(ComponentAccess::Load(world.scene, world.Find("frame"), "PhysicsBody", body, world.GetContext()).empty());
		world.Frame();
		checkJoint();

		// a waiting joint with a value which is refused: the edit goes through, the entry stays without a joint
		set("swing", "motionType", DynamicValue::MakeEnum("Static"));
		world.GetRegistry().Get<PhysicsJointsComponent>(world.Find("swing")).joints[0].state.limits = PhysicsJointLimits{ 1.0f, -1.0f };
		set("swing", "motionType", DynamicValue::MakeEnum("Dynamic"));

		CHECK(PhysicsJoints::Find(world.scene, world.Find("swing"), "hang") == nullptr);
		REQUIRE(world.Joints("swing") != nullptr);
		CHECK(world.Joints("swing")->joints.size() == 1);
	}

	TEST_CASE("A joint to the world goes with a body which is moved, and back to the same bytes")
	{
		// as an editor has it: a file which is opened and not simulated, with a door which has swung away from angle 0
		World world;

		{
			World source;
			AddDoor(source, { 0.3f, 0.1f, 0.7f });
			source.AddBody("weight", { 5.0f, 1.0f, 0.0f });
			PhysicsJoints::Add(source.scene, *source.physics, source.Find("weight"), source.Find("door"), PhysicsDistanceJointDescription{}, "rope");
			source.Simulate(15);

			CHECK(SceneFile::Load(world.scene, SaveWithoutIssues(source), world.GetContext()).issues.empty());
			world.Frame();
		}

		const Entity door = world.Find("door");
		const std::vector<std::byte> before = SaveWithoutIssues(world);
		const PhysicsJointState hinge = world.Joint("door", "hinge").GetState();
		const PhysicsJointState rope = world.Joint("weight", "rope").GetState();
		const float angle = DoorHinge(world).GetAngle();
		const PhysicsPose pose = PhysicsBodyEditing::GetSavedPose(world.GetRegistry().Get<PhysicsComponent>(door));

		TransformComponent& transform = world.GetRegistry().Get<TransformComponent>(door);
		const XMFLOAT3 position = transform.GetPosition();
		const DirectX::XMVECTOR rotation = transform.GetQuaternionRotation();

		// through the transform, as the gizmo does it
		for (int move = 1; move <= 3; move++)
		{
			transform.SetPosition({ position.x + 7.3f * static_cast<float>(move), position.y, position.z - 2.1f });
			transform.SetQuaternionRotation(DirectX::XMQuaternionMultiply(rotation, DirectX::XMQuaternionRotationAxis({ 0.0f, 1.0f, 0.0f }, 0.7f * static_cast<float>(move))));
			world.Frame();
		}

		CHECK(Distance(world.Joint("door", "hinge").GetState().frameB.position, hinge.frameB.position) > 10.0f);
		CHECK(DoorHinge(world).GetAngle() == doctest::Approx(angle).epsilon(0.001));
		CheckSameState(rope, world.Joint("weight", "rope").GetState());

		transform.SetPosition(position);
		transform.SetQuaternionRotation(rotation);
		world.Frame();

		CheckSameState(hinge, world.Joint("door", "hinge").GetState());
		CHECK((SaveWithoutIssues(world) == before));

		// and as ComponentAccess does it for an undone command
		PhysicsBodyEditing::Move(world.scene, door, { 1.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		world.Frame();
		CHECK(Distance(world.Joint("door", "hinge").GetState().frameB.position, hinge.frameB.position) > 0.5f);

		PhysicsBodyEditing::Move(world.scene, door, pose.position, pose.rotation);
		world.Frame();
		CheckSameState(hinge, world.Joint("door", "hinge").GetState());
		CHECK((SaveWithoutIssues(world) == before));

		// the hinge is where it went: the moved door doesn't fly back
		transform.SetPosition({ position.x + 20.0f, position.y, position.z });
		world.Frame();
		world.Simulate(50);
		CHECK(GetPosition(world, "door").x > 19.0f);
	}
}
