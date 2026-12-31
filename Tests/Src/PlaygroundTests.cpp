// character, vehicle and course of the playground sample, compiled from the source of Sandbox
#include "../../Sandbox/Src/Playground/PlayerCharacter.h"
#include "../../Sandbox/Src/Playground/PlaygroundCourse.h"
#include "../../Sandbox/Src/Playground/PlaygroundLayers.h"
#include "../../Sandbox/Src/Playground/Vehicle.h"
#include "Physics/PhysicsShape.h"

#include <doctest/doctest.h>

#include <random>

namespace
{
	using DirectX::XMFLOAT2;
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;

	constexpr float timestep = 0.02f;

	std::unique_ptr<PhysicsWorld> CreateWorld()
	{
		PhysicsWorldOptions options;
		options.SetSolver(PhysicsSolver::TemporalGaussSeidel);

		return PhysicsWorld::Create(options);
	}

	std::unique_ptr<PhysicsBody> CreateBox(PhysicsWorld& world, XMFLOAT3 halfExtents, XMFLOAT3 position, XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f })
	{
		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(halfExtents);
		description.motionType = PhysicsMotionType::Static;
		description.position = position;
		description.rotation = rotation;

		return world.CreateBody(description);
	}

	// slab whose top starts on the ground at z and goes up towards +Z
	std::unique_ptr<PhysicsBody> CreateRamp(PhysicsWorld& world, float degrees, float z, float length)
	{
		const float angle = DirectX::XMConvertToRadians(degrees);
		constexpr float halfThickness = 0.15f;

		XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(-angle, 0.0f, 0.0f));

		return CreateBox(world, { 2.0f, halfThickness, 0.5f * length },
			{ 0.0f, 0.5f * length * std::sin(angle) - halfThickness * std::cos(angle), z + 0.5f * length * std::cos(angle) + halfThickness * std::sin(angle) }, rotation);
	}

	// world with a flat ground and a character standing on it
	struct Ground
	{
		std::unique_ptr<PhysicsWorld> world = CreateWorld();
		std::unique_ptr<PhysicsBody> ground = CreateBox(*world, { 100.0f, 0.5f, 100.0f }, { 0.0f, -0.5f, 0.0f });
		std::vector<std::unique_ptr<PhysicsBody>> scenery;
		PlayerCharacter character{ *world, { 0.0f, 0.92f, 0.0f } };

		void Step(const CharacterInput& input = {}, unsigned int count = 1)
		{
			for (unsigned int i = 0; i < count; i++)
				world->Update(timestep, [&](float deltaTime) { character.Update(deltaTime, input); });
		}
	};

	CharacterInput Forward(bool run = false)
	{
		return { .move = { 0.0f, 1.0f }, .run = run };
	}

	// the whole course, with a character and a vehicle
	struct Course
	{
		std::unique_ptr<PhysicsWorld> world = CreateWorld();
		PlaygroundCourse course{ *world };
		PlayerCharacter character{ *world, { 0.0f, 0.92f, 0.0f } };
		VehicleInput vehicleInput;
		std::unique_ptr<Vehicle> vehicle;

		void Step(const CharacterInput& input = {}, unsigned int count = 1)
		{
			for (unsigned int i = 0; i < count; i++)
				world->Update(timestep, [&](float deltaTime)
					{
						course.FixedUpdate(deltaTime);
						character.Update(deltaTime, input);

						if (vehicle)
							vehicle->FixedUpdate(deltaTime, vehicleInput);
					});
		}

		// walks straight there, false when it doesn't arrive
		bool Walk(float x, float z, unsigned int maxSteps = 600)
		{
			for (unsigned int i = 0; i < maxSteps; i++)
			{
				const XMFLOAT3 position = character.GetPosition();
				const float wayX = x - position.x;
				const float wayZ = z - position.z;
				const float distance = std::sqrt(wayX * wayX + wayZ * wayZ);

				if (distance < 0.2f)
					return true;

				const float part = std::min(distance / 0.5f, 1.0f) / distance;

				Step({ .move = { wayX * part, wayZ * part } });
			}

			return false;
		}
	};

	// ground and a vehicle, without a character
	struct Road
	{
		std::unique_ptr<PhysicsWorld> world = CreateWorld();
		std::unique_ptr<PhysicsBody> ground = CreateBox(*world, { 500.0f, 0.5f, 500.0f }, { 0.0f, -0.5f, 0.0f });
		Vehicle vehicle{ *world, { 0.0f, 1.0f, 0.0f }, 0.0f };

		void Step(const VehicleInput& input, float seconds)
		{
			for (unsigned int i = 0; i < unsigned int(seconds / timestep); i++)
				world->Update(timestep, [&](float deltaTime) { vehicle.FixedUpdate(deltaTime, input); });
		}

		XMFLOAT3 GetPosition() const
		{
			return vehicle.GetBody().GetPose().position;
		}

		float GetUprightness() const
		{
			const XMFLOAT4 rotation = vehicle.GetBody().GetPose().rotation;

			return 1.0f - 2.0f * (rotation.x * rotation.x + rotation.z * rotation.z);
		}
	};
}

TEST_SUITE_BEGIN("Playground");

TEST_CASE("the character walks and runs at the wanted speed")
{
	for (const bool run : { false, true })
	{
		Ground scene;
		scene.Step({}, 10);
		scene.Step(Forward(run), 25);

		const float start = scene.character.GetPosition().z;
		scene.Step(Forward(run), 50);

		CHECK(scene.character.GetPosition().z - start == doctest::Approx(run ? PlayerCharacter::runSpeed : PlayerCharacter::walkSpeed).epsilon(0.02));
		CHECK(scene.character.IsOnGround());
		CHECK(scene.character.GetFeetHeight() == doctest::Approx(0.02f).epsilon(0.5));
	}
}

TEST_CASE("the character walks up and down slopes at the same speed")
{
	for (const float angle : { 20.0f, 35.0f, 50.0f })
	{
		CAPTURE(angle);

		Ground scene;
		scene.scenery.push_back(CreateRamp(*scene.world, angle, 2.0f, 20.0f));
		scene.Step({}, 10);
		scene.Step(Forward(), 75);

		XMFLOAT3 start = scene.character.GetPosition();
		CHECK(start.y > 0.9f + 0.5f * std::sin(DirectX::XMConvertToRadians(angle)));

		scene.Step(Forward(), 50);
		XMFLOAT3 end = scene.character.GetPosition();

		CHECK(std::hypot(end.x - start.x, end.y - start.y, end.z - start.z) == doctest::Approx(PlayerCharacter::walkSpeed).epsilon(0.03));
		CHECK(scene.character.GetSlopeAngle() == doctest::Approx(angle).epsilon(0.02));

		// and down again, without leaving the ground
		const CharacterInput back = { .move = { 0.0f, -1.0f } };
		scene.Step(back, 10);
		start = scene.character.GetPosition();

		bool stayed = true;

		for (unsigned int i = 0; i < 40; i++)
		{
			scene.Step(back);
			stayed = stayed && scene.character.IsOnGround();
		}

		end = scene.character.GetPosition();

		CHECK(stayed);
		CHECK(std::hypot(end.x - start.x, end.y - start.y, end.z - start.z) == doctest::Approx(0.8f * PlayerCharacter::walkSpeed).epsilon(0.03));
	}
}

TEST_CASE("the character can't climb a slope of 60 degrees and slides down on it")
{
	Ground scene;
	scene.scenery.push_back(CreateRamp(*scene.world, 60.0f, 2.0f, 10.0f));
	scene.Step({}, 10);
	scene.Step(Forward(), 150);

	CHECK(scene.character.GetFeetHeight() < 0.3f);

	// put halfway up
	scene.character.Teleport({ 0.0f, 5.5f, 4.6f });
	scene.Step({}, 150);

	CHECK(scene.character.GetFeetHeight() < 0.3f);
}

TEST_CASE("the character climbs steps up to 35 cm and stays on the ground walking down")
{
	for (const float height : { 0.15f, 0.25f, 0.35f, 0.5f })
	{
		CAPTURE(height);

		Ground scene;

		for (unsigned int step = 0; step < 4; step++)
		{
			const float top = float(step + 1) * height;
			const float depth = step < 3 ? 0.5f : 4.0f;

			scene.scenery.push_back(CreateBox(*scene.world, { 1.0f, 0.5f * top, 0.5f * depth }, { 0.0f, 0.5f * top, 2.0f + 0.5f * float(step) + 0.5f * depth }));
		}

		scene.Step({}, 10);

		for (unsigned int i = 0; i < 250 && scene.character.GetPosition().z < 5.0f; i++)
			scene.Step(Forward());

		if (height > PlayerCharacter::stepHeight)
		{
			CHECK(scene.character.GetPosition().z < 2.0f);
			CHECK(scene.character.GetFeetHeight() < 0.1f);
			continue;
		}

		CHECK(scene.character.GetPosition().z >= 5.0f);
		CHECK(scene.character.GetFeetHeight() == doctest::Approx(4.0f * height + 0.02f).epsilon(0.05));
		CHECK(scene.character.IsOnGround());

		bool stayed = true;

		for (unsigned int i = 0; i < 250 && scene.character.GetPosition().z > 0.5f; i++)
		{
			scene.Step({ .move = { 0.0f, -1.0f } });
			stayed = stayed && scene.character.IsOnGround();
		}

		CHECK(stayed);
		CHECK(scene.character.GetFeetHeight() < 0.1f);
	}
}

TEST_CASE("the character jumps as high as it should, not through a ceiling")
{
	{
		Ground scene;
		scene.Step({}, 10);

		const float start = scene.character.GetFeetHeight();
		float highest = start;

		scene.Step({ .jump = true });

		for (unsigned int i = 0; i < 60; i++)
		{
			scene.Step();
			highest = std::max(highest, scene.character.GetFeetHeight());
		}

		CHECK(highest - start == doctest::Approx(PlayerCharacter::jumpHeight).epsilon(0.02));
		CHECK(scene.character.IsOnGround());
	}

	{
		Ground scene;
		scene.scenery.push_back(CreateBox(*scene.world, { 2.0f, 0.1f, 2.0f }, { 0.0f, 2.2f, 0.0f }));
		scene.Step({}, 10);
		scene.Step({ .jump = true });

		float highest = 0.0f;

		for (unsigned int i = 0; i < 60; i++)
		{
			scene.Step();
			highest = std::max(highest, scene.character.GetPosition().y + 0.5f * PlayerCharacter::height);
		}

		CHECK(highest > 2.0f);
		CHECK(highest <= 2.101f);
		CHECK(scene.character.IsOnGround());
	}
}

TEST_CASE("the character stops at walls, slides along them and doesn't get through a corner")
{
	Ground scene;
	scene.scenery.push_back(CreateBox(*scene.world, { 20.0f, 2.0f, 0.5f }, { 0.0f, 2.0f, 3.5f }));
	scene.Step({}, 10);
	scene.Step(Forward(), 100);

	CHECK(scene.character.GetPosition().z == doctest::Approx(3.0f - PlayerCharacter::radius).epsilon(0.01));

	const float start = scene.character.GetPosition().x;
	scene.Step({ .move = { 0.7071f, 0.7071f } }, 100);

	CHECK(scene.character.GetPosition().x - start > 4.0f);
	CHECK(scene.character.GetPosition().z <= 3.0f - PlayerCharacter::radius + 0.01f);
	CHECK(scene.character.GetFeetHeight() < 0.1f);

	// a second wall makes a corner
	scene.scenery.push_back(CreateBox(*scene.world, { 0.5f, 2.0f, 20.0f }, { scene.character.GetPosition().x + 2.0f, 2.0f, -17.0f }));
	const float corner = scene.character.GetPosition().x + 1.5f - PlayerCharacter::radius;

	scene.Step({ .move = { 0.7071f, 0.7071f } }, 100);

	CHECK(scene.character.GetPosition().x == doctest::Approx(corner).epsilon(0.01));
	CHECK(scene.character.GetPosition().z == doctest::Approx(3.0f - PlayerCharacter::radius).epsilon(0.01));
	CHECK(scene.character.GetFeetHeight() < 0.1f);
}

TEST_CASE("a long random walk neither falls through the course nor gets stuck")
{
	Course scene;

	std::mt19937 random(12345);
	std::uniform_real_distribution<float> angle(0.0f, DirectX::XM_2PI);
	std::uniform_int_distribution<int> chance(0, 5);

	CharacterInput input;
	XMFLOAT3 windowStart = scene.character.GetPosition();
	float windowDistance = 0.0f;

	float lowest = 0.0f;
	unsigned int stuckWindows = 0;

	for (unsigned int i = 0; i < 15000; i++)
	{
		if (i % 60 == 0)
		{
			float direction = angle(random);
			const XMFLOAT3 position = scene.character.GetPosition();

			// back towards the middle from far away, so it stays among the obstacles
			if (std::abs(position.x) > 20.0f || std::abs(position.z) > 20.0f)
				direction = std::atan2(-position.x, -position.z);

			input.move = { std::sin(direction), std::cos(direction) };
			input.run = chance(random) < 2;
			input.jump = chance(random) == 0;
		}

		scene.Step(input);
		input.jump = false;

		lowest = std::min(lowest, scene.character.GetFeetHeight());

		const XMFLOAT3 position = scene.character.GetPosition();
		windowDistance = std::max(windowDistance, std::hypot(position.x - windowStart.x, position.y - windowStart.y, position.z - windowStart.z));

		if ((i + 1) % 500 == 0)
		{
			if (windowDistance < 1.0f)
				stuckWindows++;

			windowStart = position;
			windowDistance = 0.0f;
		}
	}

	CHECK(lowest > -0.05f);
	CHECK(stuckWindows == 0);
}

TEST_CASE("the character pushes a crate but not a heavy block")
{
	Course scene;
	scene.Step({}, 100);

	const XMFLOAT3 crate = scene.course.GetCrate().GetPose().position;

	scene.character.Teleport({ crate.x, 0.92f, crate.z + 1.5f });
	scene.Step({ .move = { 0.0f, -1.0f } }, 75);

	CHECK(crate.z - scene.course.GetCrate().GetPose().position.z > 1.0f);

	const XMFLOAT3 block = scene.course.GetHeavyBlock().GetPose().position;

	scene.character.Teleport({ block.x, 0.92f, block.z + 1.8f });
	scene.Step({ .move = { 0.0f, -1.0f } }, 100);

	CHECK(std::abs(scene.course.GetHeavyBlock().GetPose().position.z - block.z) < 0.02f);
	CHECK(scene.character.GetPosition().z > block.z + 0.9f);
}

TEST_CASE("the character rides the lift and steps onto the landing")
{
	Course scene;
	const XMFLOAT3 lift = PlaygroundCourse::liftCenter;

	scene.character.Teleport({ lift.x, 1.05f, lift.z });
	scene.Step({}, 20);
	CHECK(scene.character.IsOnGround());

	bool stayed = true;

	// up and down again, the cycle is 13.8 s
	for (unsigned int i = 0; i < 670; i++)
	{
		scene.Step();
		stayed = stayed && scene.character.IsOnGround() && std::abs(scene.character.GetFeetHeight() - 0.1f - scene.course.GetLiftHeight()) < 0.1f;
	}

	CHECK(stayed);

	while (scene.course.GetLiftHeight() < PlaygroundCourse::liftTravel - 0.001f)
		scene.Step();

	CHECK(scene.Walk(lift.x + 2.5f, lift.z));
	CHECK(scene.character.IsOnGround());
	CHECK(scene.character.GetFeetHeight() == doctest::Approx(PlaygroundCourse::liftTravel + 0.12f).epsilon(0.02));
}

TEST_CASE("the door opens away from who comes and closes behind them")
{
	const XMFLOAT3 door = PlaygroundCourse::doorCenter;

	for (const float side : { 1.0f, -1.0f })
	{
		CAPTURE(side);

		Course scene;
		scene.character.Teleport({ door.x, 0.92f, door.z + side * 4.0f });
		scene.Step({}, 100);

		CHECK(scene.course.GetBodiesAtDoor() == 0);
		CHECK(std::abs(scene.course.GetDoorAngle()) < 0.02f);

		CHECK(scene.Walk(door.x, door.z + side * 1.5f));
		scene.Step({}, 150);

		CHECK(scene.course.GetBodiesAtDoor() == 1);
		CHECK(scene.course.GetDoorAngle() * side > 1.4f);

		// through the door and away on the other side
		CHECK(scene.Walk(door.x, door.z - side * 3.0f));
		scene.Step({}, 200);

		CHECK(scene.course.GetBodiesAtDoor() == 0);
		CHECK(std::abs(scene.course.GetDoorAngle()) < 0.05f);
	}
}

TEST_CASE("the door closes when the body in front of it is destroyed")
{
	Course scene;

	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsSphereShape>(0.2f);
	description.position = { PlaygroundCourse::doorCenter.x, 0.2f, PlaygroundCourse::doorCenter.z + 1.5f };
	description.layer = PlaygroundLayers::loose;

	std::unique_ptr<PhysicsBody> ball = scene.world->CreateBody(description);
	scene.Step({}, 150);

	CHECK(scene.course.GetBodiesAtDoor() == 1);
	CHECK(scene.course.GetDoorAngle() > 1.4f);

	ball.reset();
	scene.Step({}, 200);

	CHECK(scene.course.GetBodiesAtDoor() == 0);
	CHECK(std::abs(scene.course.GetDoorAngle()) < 0.05f);
}

TEST_CASE("the chain holds its heavy ball")
{
	Course scene;
	float longest = 0.0f;
	float fastest = 0.0f;

	for (unsigned int i = 0; i < 1000; i++)
	{
		scene.Step();

		longest = std::max(longest, scene.course.GetBallDistance());

		const XMFLOAT3 velocity = scene.course.GetBall().GetLinearVelocity();
		fastest = std::max(fastest, std::hypot(velocity.x, velocity.y, velocity.z));
	}

	CHECK(longest < scene.course.GetChainLength() + 0.1f);
	CHECK(scene.course.GetBallDistance() > scene.course.GetChainLength() - 0.1f);
	CHECK(fastest < 6.0f);
}

TEST_CASE("the vehicle rests at the height of its suspension")
{
	Road road;
	road.Step({}, 3.0f);

	// each wheel carries a quarter with a spring of 30000 newtons per metre
	const float compression = Vehicle::mass * 9.81f / 4.0f / 30000.0f;
	const float height = Vehicle::suspensionLength + Vehicle::wheelRadius - compression + 0.2f;

	CHECK(road.GetPosition().y == doctest::Approx(height).epsilon(0.02));
	CHECK(road.GetUprightness() > 0.999f);

	for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
		CHECK(road.vehicle.IsWheelOnGround(i));

	const XMFLOAT3 start = road.GetPosition();
	road.Step({}, 3.0f);

	CHECK(std::hypot(road.GetPosition().x - start.x, road.GetPosition().z - start.z) < 0.01f);
}

TEST_CASE("the vehicle reaches its speed and brakes to a stop")
{
	Road road;
	road.Step({}, 2.0f);
	road.Step({ .throttle = 1.0f }, 6.0f);

	CHECK(road.vehicle.GetForwardSpeed() > 14.0f);
	CHECK(road.vehicle.GetForwardSpeed() < 15.2f);
	CHECK(std::abs(road.GetPosition().x) < 0.5f);
	CHECK(road.GetUprightness() > 0.99f);

	const float start = road.GetPosition().z;
	road.Step({ .brake = true }, 3.0f);

	CHECK(std::abs(road.vehicle.GetForwardSpeed()) < 0.05f);
	CHECK(road.GetPosition().z - start < 20.0f);

	// and drives backwards
	road.Step({ .throttle = -1.0f }, 3.0f);

	CHECK(road.vehicle.GetForwardSpeed() < -5.0f);
}

TEST_CASE("the vehicle turns to where it is steered and stays upright")
{
	for (const float steer : { 1.0f, -1.0f })
	{
		CAPTURE(steer);

		Road road;
		road.Step({}, 2.0f);
		road.Step({ .throttle = 1.0f }, 4.0f);

		float leastUpright = 1.0f;

		for (unsigned int i = 0; i < 20; i++)
		{
			road.Step({ .throttle = 1.0f, .steer = steer }, 0.04f);
			leastUpright = std::min(leastUpright, road.GetUprightness());
		}

		CHECK(road.GetPosition().x * steer > 0.3f);

		for (unsigned int i = 0; i < 100; i++)
		{
			road.Step({ .throttle = 1.0f, .steer = steer }, 0.04f);
			leastUpright = std::min(leastUpright, road.GetUprightness());
		}

		CHECK(leastUpright > 0.95f);
		CHECK(road.vehicle.GetForwardSpeed() > 8.0f);
	}
}

TEST_CASE("the vehicle stands still when parked on a slope of 10 degrees")
{
	const float angle = DirectX::XMConvertToRadians(10.0f);

	// parked up, down and across
	for (const float yaw : { 0.0f, DirectX::XM_PI, DirectX::XM_PIDIV2 })
	{
		CAPTURE(yaw);

		std::unique_ptr<PhysicsWorld> world = CreateWorld();

		XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(-angle, 0.0f, 0.0f));
		const std::unique_ptr<PhysicsBody> slope = CreateBox(*world, { 50.0f, 0.5f, 50.0f }, { 0.0f, -0.5f * std::cos(angle), 0.5f * std::sin(angle) }, rotation);

		Vehicle vehicle(*world, { 0.0f, 1.0f, 0.0f }, yaw);

		const auto step = [&](unsigned int count)
			{
				for (unsigned int i = 0; i < count; i++)
					world->Update(timestep, [&](float deltaTime) { vehicle.FixedUpdate(deltaTime, {}); });
			};

		step(200);
		const XMFLOAT3 start = vehicle.GetBody().GetPose().position;
		step(500);
		const XMFLOAT3 end = vehicle.GetBody().GetPose().position;

		CHECK(std::hypot(end.x - start.x, end.y - start.y, end.z - start.z) < 0.05f);
	}
}

TEST_SUITE_END();
