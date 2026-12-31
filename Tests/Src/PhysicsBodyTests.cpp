// shapes and dynamics of bodies, without a scene
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"

#include <doctest/doctest.h>

#include <algorithm>

namespace
{
	constexpr float step = 0.02f;
	constexpr float gravity = 9.81f;
	constexpr float radius = 0.5f;

	std::unique_ptr<PhysicsWorld> CreateWorld(bool withGravity = true)
	{
		PhysicsWorldOptions options;

		if (!withGravity)
			options.SetGravity({ 0.0f, 0.0f, 0.0f });

		return PhysicsWorld::Create(options);
	}

	void Simulate(PhysicsWorld& world, int steps)
	{
		for (int i = 0; i < steps; i++)
			world.Update(step);
	}

	PhysicsBodyDescription Describe(std::shared_ptr<const PhysicsShape> shape, DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f })
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.position = position;

		return description;
	}

	std::shared_ptr<PhysicsShape> Sphere()
	{
		return std::make_shared<PhysicsSphereShape>(radius);
	}

	std::shared_ptr<PhysicsShape> Box(float x = 0.5f, float y = 0.5f, float z = 0.5f)
	{
		return std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ x, y, z });
	}

	// box whose top is at y = 0
	std::unique_ptr<PhysicsBody> CreateGround(PhysicsWorld& world, float friction = 0.6f)
	{
		PhysicsBodyDescription description = Describe(Box(50.0f, 0.5f, 50.0f), { 0.0f, -0.5f, 0.0f });
		description.motionType = PhysicsMotionType::Static;
		description.friction = friction;

		return world.CreateBody(description);
	}

	// floor at y = 0 facing up, made of quads which don't share vertices
	std::shared_ptr<PhysicsShape> Floor(int quadsX, int quadsZ, float size)
	{
		std::vector<DirectX::XMFLOAT3> vertices;
		std::vector<std::uint32_t> indices;

		for (int x = 0; x < quadsX; x++)
			for (int z = 0; z < quadsZ; z++)
			{
				const float left = (static_cast<float>(x) - static_cast<float>(quadsX) * 0.5f) * size;
				const float back = (static_cast<float>(z) - static_cast<float>(quadsZ) * 0.5f) * size;
				const std::uint32_t first = static_cast<std::uint32_t>(vertices.size());

				vertices.push_back({ left, 0.0f, back });
				vertices.push_back({ left, 0.0f, back + size });
				vertices.push_back({ left + size, 0.0f, back + size });
				vertices.push_back({ left + size, 0.0f, back });

				// clockwise seen from above
				for (const std::uint32_t index : { 0u, 1u, 2u, 0u, 2u, 3u })
					indices.push_back(first + index);
			}

		return std::make_shared<PhysicsMeshShape>(vertices, indices);
	}

	// cube of half size 0.5 with its bottom at the origin
	std::shared_ptr<PhysicsShape> CubeHull()
	{
		std::vector<DirectX::XMFLOAT3> points = { { 0.0f, 0.5f, 0.0f }, { 0.1f, 0.2f, 0.1f } };

		for (const float x : { -0.5f, 0.5f })
			for (const float y : { 0.0f, 1.0f })
				for (const float z : { -0.5f, 0.5f })
					points.push_back({ x, y, z });

		return std::make_shared<PhysicsConvexShape>(points);
	}

	void CheckVector(const DirectX::XMFLOAT3& value, float x, float y, float z, float tolerance = 0.001f)
	{
		CHECK(std::fabs(value.x - x) <= tolerance);
		CHECK(std::fabs(value.y - y) <= tolerance);
		CHECK(std::fabs(value.z - z) <= tolerance);
	}
}

TEST_SUITE("Physics")
{
	TEST_CASE("A convex hull rests on the ground")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world);
		const std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(CubeHull(), { 0.0f, 1.0f, 0.0f }));

		Simulate(*world, 150);

		CHECK(std::fabs(body->GetPose().position.y) < 0.02f);
		CheckVector(body->GetCenterOfMass(), 0.0f, 0.5f, 0.0f);
	}

	TEST_CASE("A convex hull with many points is simplified")
	{
		std::vector<DirectX::XMFLOAT3> points;

		for (int i = 0; i < 2000; i++)
		{
			const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / 2000.0f;
			const float ring = std::sqrt(1.0f - y * y);
			const float angle = 2.399963f * static_cast<float>(i);

			points.push_back({ radius * ring * std::cos(angle), radius * y, radius * ring * std::sin(angle) });
		}

		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world);
		const std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(std::make_shared<PhysicsConvexShape>(points), { 0.0f, 1.0f, 0.0f }));

		Simulate(*world, 150);

		CHECK(body->GetPose().position.y == doctest::Approx(radius).epsilon(0.05));
	}

	TEST_CASE("Points without a volume can't be a convex hull")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();

		const std::vector<std::vector<DirectX::XMFLOAT3>> clouds = {
			{ { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 1, 0, 1 } }, // flat
			{ { 0, 0, 0 }, { 1, 1, 0 }, { 0, 0, 1 }, { 1, 1, 1 }, { 2, 2, 0.5f } }, // tilted plane
			{ { 0, 0, 0 }, { 1, 1, 1 }, { 2, 2, 2 }, { 3, 3, 3 } }, // line
			{ { 1, 1, 1 }, { 1, 1, 1 }, { 1, 1, 1 }, { 1, 1, 1 } } // point
		};

		for (const std::vector<DirectX::XMFLOAT3>& cloud : clouds)
			CHECK_THROWS(world->CreateBody(Describe(std::make_shared<PhysicsConvexShape>(cloud))));

		const std::vector<DirectX::XMFLOAT3> tooFew = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
		CHECK_THROWS(PhysicsConvexShape{ tooFew });
	}

	TEST_CASE("A triangle mesh is one-sided")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();

		PhysicsBodyDescription description = Describe(Floor(4, 4, 2.5f));
		description.motionType = PhysicsMotionType::Static;
		const std::unique_ptr<PhysicsBody> floor = world->CreateBody(description);

		const std::optional<PhysicsRaycastHit> front = world->Raycast({ 0.3f, 5.0f, 0.2f }, { 0.0f, -1.0f, 0.0f }, 10.0f);

		REQUIRE(front.has_value());
		CHECK(front->distance == doctest::Approx(5.0f));
		CheckVector(front->normal, 0.0f, 1.0f, 0.0f);
		CHECK_FALSE(world->Raycast({ 0.3f, -5.0f, 0.2f }, { 0.0f, 1.0f, 0.0f }, 10.0f).has_value());

		const std::unique_ptr<PhysicsBody> falling = world->CreateBody(Describe(Sphere(), { 1.0f, 2.0f, 1.0f }));

		PhysicsBodyDescription rising = Describe(Sphere(), { -2.0f, -2.0f, -2.0f });
		rising.gravityEnabled = false;
		const std::unique_ptr<PhysicsBody> passing = world->CreateBody(rising);
		passing->SetLinearVelocity({ 0.0f, 4.0f, 0.0f });

		Simulate(*world, 100);

		CHECK(falling->GetPose().position.y == doctest::Approx(radius).epsilon(0.05));
		CHECK(passing->GetPose().position.y > 3.0f);
	}

	TEST_CASE("A box slides over unwelded triangles without stumbling")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();

		PhysicsBodyDescription floorDescription = Describe(Floor(80, 8, 0.25f));
		floorDescription.motionType = PhysicsMotionType::Static;
		floorDescription.friction = 0.0f;
		const std::unique_ptr<PhysicsBody> floor = world->CreateBody(floorDescription);

		PhysicsBodyDescription description = Describe(Box(0.3f, 0.2f, 0.3f), { -8.0f, 0.2f, 0.05f });
		description.friction = 0.0f;
		const std::unique_ptr<PhysicsBody> box = world->CreateBody(description);
		box->SetLinearVelocity({ 5.0f, 0.0f, 0.0f });

		float largest = 0.0f;

		for (int i = 0; i < 150; i++)
		{
			world->Update(step);
			largest = std::max(largest, std::fabs(box->GetLinearVelocity().y));
		}

		CHECK(largest < 0.05f);
		CHECK(box->GetPose().position.x == doctest::Approx(7.0f).epsilon(0.02));
	}

	TEST_CASE("Triangle meshes are only for static and kinematic bodies which are not triggers")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::shared_ptr<PhysicsShape> mesh = Floor(1, 1, 1.0f);
		const std::shared_ptr<PhysicsShape> compound = std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{ { Box() }, { mesh } });

		for (const std::shared_ptr<PhysicsShape>& shape : { mesh, compound })
		{
			PhysicsBodyDescription description = Describe(shape);
			CHECK_THROWS(world->CreateBody(description));

			description.motionType = PhysicsMotionType::Static;
			description.isTrigger = true;
			CHECK_THROWS(world->CreateBody(description));

			description.isTrigger = false;
			CHECK_NOTHROW(world->CreateBody(description));

			description.motionType = PhysicsMotionType::Kinematic;
			description.mass = 3.0f;
			const std::unique_ptr<PhysicsBody> kinematic = world->CreateBody(description);

			CHECK(kinematic->GetMass() == doctest::Approx(3.0f));

			kinematic->SetMass(5.0f);
			kinematic->SetCenterOfMass({ 0.0f, 0.25f, 0.0f });
			kinematic->SetKinematicTarget({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 1);

			CHECK(kinematic->GetMass() == doctest::Approx(5.0f));
			CHECK(kinematic->GetPose().position.y == doctest::Approx(1.0f));
		}

		const std::vector<DirectX::XMFLOAT3> line = { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 } };
		const std::vector<std::uint32_t> triangle = { 0, 1, 2 };
		PhysicsBodyDescription degenerate = Describe(std::make_shared<PhysicsMeshShape>(line, triangle));
		degenerate.motionType = PhysicsMotionType::Static;
		CHECK_THROWS(world->CreateBody(degenerate));

		const std::vector<std::uint32_t> outside = { 0, 1, 3 };
		const std::vector<std::uint32_t> incomplete = { 0, 1 };
		CHECK_THROWS(PhysicsMeshShape(line, outside));
		CHECK_THROWS(PhysicsMeshShape(line, incomplete));

		// errors of failed cooking don't stay for later calls
		CHECK_NOTHROW(world->CreateBody(Describe(Sphere())));
	}

	TEST_CASE("A compound has the center of mass of its parts")
	{
		const std::shared_ptr<PhysicsShape> shape = std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{
			{ Box(1.0f, 0.25f, 0.25f), { 1.0f, 0.0f, 0.0f } },
			{ Box(0.25f, 0.75f, 0.25f), { 0.25f, 1.0f, 0.0f } } });

		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world);
		const std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(shape, { 0.0f, 0.5f, 0.0f }));

		// volumes of the parts are 0.5 and 0.375
		const float x = (0.5f * 1.0f + 0.375f * 0.25f) / 0.875f;
		const float y = 0.375f / 0.875f;

		CheckVector(body->GetCenterOfMass(), x, y, 0.0f);

		body->SetMass(10.0f);
		CheckVector(body->GetCenterOfMass(), x, y, 0.0f);

		Simulate(*world, 150);

		CHECK(body->GetPose().position.y == doctest::Approx(0.25f).epsilon(0.05));
		CHECK(std::fabs(body->GetPose().rotation.z) < 0.01f);

		// one body, though both parts are inside
		CHECK(world->OverlapSphere({ 0.25f, 0.5f, 0.0f }, 5.0f).size() == 2);

		const std::vector<PhysicsCompoundPart> nested = { { shape } };
		CHECK_THROWS(PhysicsCompoundShape{ nested });
		CHECK_THROWS(PhysicsCompoundShape{ std::vector<PhysicsCompoundPart>{} });
		CHECK_THROWS(PhysicsCompoundShape{ std::vector<PhysicsCompoundPart>(1) });
	}

	TEST_CASE("Parts of a compound have their own friction")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world, 0.0f);

		const auto CreateSled = [&](float bottomFriction, float topFriction, float z)
			{
				std::vector<PhysicsCompoundPart> parts = { { Box(1.0f, 0.1f, 1.0f) }, { Box(0.2f, 0.2f, 0.2f), { 0.0f, 0.3f, 0.0f } } };
				parts[0].friction = bottomFriction;
				parts[1].friction = topFriction;

				std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(std::make_shared<PhysicsCompoundShape>(parts), { 0.0f, 0.1f, z }));
				body->SetLinearVelocity({ 4.0f, 0.0f, 0.0f });

				return body;
			};

		const std::unique_ptr<PhysicsBody> smooth = CreateSled(0.0f, 1.0f, -3.0f);
		const std::unique_ptr<PhysicsBody> rough = CreateSled(1.0f, 0.0f, 3.0f);

		Simulate(*world, 25);

		CHECK(smooth->GetLinearVelocity().x == doctest::Approx(4.0f).epsilon(0.01));
		// friction of both sides is averaged
		CHECK(rough->GetLinearVelocity().x == doctest::Approx(4.0f - 0.5f * gravity * 0.5f).epsilon(0.05));
	}

	TEST_CASE("Shapes are shared between worlds and bodies outlive them")
	{
		std::shared_ptr<PhysicsShape> floorShape = Floor(2, 2, 5.0f);
		std::shared_ptr<PhysicsShape> hullShape = CubeHull();

		std::unique_ptr<PhysicsWorld> first = CreateWorld();
		std::unique_ptr<PhysicsWorld> second = CreateWorld();
		std::vector<std::unique_ptr<PhysicsBody>> bodies;

		for (PhysicsWorld* pWorld : { first.get(), second.get() })
		{
			PhysicsBodyDescription floor = Describe(floorShape);
			floor.motionType = PhysicsMotionType::Static;

			bodies.push_back(pWorld->CreateBody(floor));
			bodies.push_back(pWorld->CreateBody(Describe(hullShape, { 0.0f, 0.5f, 0.0f })));
		}

		floorShape.reset();
		hullShape.reset();
		bodies[0].reset();
		bodies[1].reset();
		first.reset();

		Simulate(*second, 100);

		CHECK(std::fabs(bodies[3]->GetPose().position.y) < 0.02f);

		// cooked data stays valid when every world is gone for a while
		const std::shared_ptr<PhysicsShape> kept = CubeHull();
		bodies.clear();
		second->CreateBody(Describe(kept));
		second.reset();

		const std::unique_ptr<PhysicsWorld> third = CreateWorld();
		CHECK_NOTHROW(third->CreateBody(Describe(kept)));
	}

	TEST_CASE("Forces and impulses turn a body")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld(false);

		constexpr float mass = 2.0f;
		constexpr float inertia = 0.4f * mass * radius * radius;

		PhysicsBodyDescription description = Describe(Sphere(), { 1.0f, 2.0f, 3.0f });
		description.mass = mass;
		description.angularDamping = 0.0f;

		const DirectX::XMFLOAT3 top = { 1.0f, 2.0f + radius, 3.0f };

		std::unique_ptr<PhysicsBody> body = world->CreateBody(description);
		body->AddForceAtPosition({ 10.0f, 0.0f, 0.0f }, top);
		Simulate(*world, 1);

		CheckVector(body->GetLinearVelocity(), 10.0f * step / mass, 0.0f, 0.0f);
		CheckVector(body->GetAngularVelocity(), 0.0f, 0.0f, -radius * 10.0f * step / inertia);

		body = world->CreateBody(description);
		body->AddImpulseAtPosition({ 2.0f, 0.0f, 0.0f }, top);
		Simulate(*world, 1);

		CheckVector(body->GetLinearVelocity(), 2.0f / mass, 0.0f, 0.0f);
		CheckVector(body->GetAngularVelocity(), 0.0f, 0.0f, -radius * 2.0f / inertia);

		body = world->CreateBody(description);
		body->AddTorque({ 0.0f, 4.0f, 0.0f });
		Simulate(*world, 1);

		CheckVector(body->GetAngularVelocity(), 0.0f, 4.0f * step / inertia, 0.0f);

		body = world->CreateBody(description);
		body->AddAngularImpulse({ 0.0f, 1.0f, 0.0f });
		Simulate(*world, 1);

		CheckVector(body->GetAngularVelocity(), 0.0f, 1.0f / inertia, 0.0f);

		// mass and inertia change together
		body = world->CreateBody(description);
		body->SetMass(4.0f);
		CHECK(body->GetMass() == doctest::Approx(4.0f));

		body->AddImpulse({ 4.0f, 0.0f, 0.0f });
		body->AddAngularImpulse({ 0.0f, 0.4f, 0.0f });
		Simulate(*world, 1);

		CheckVector(body->GetLinearVelocity(), 1.0f, 0.0f, 0.0f);
		CheckVector(body->GetAngularVelocity(), 0.0f, 1.0f, 0.0f);
	}

	TEST_CASE("Velocity at a point includes the turning around the center of mass")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld(false);
		const std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(Sphere(), { 10.0f, 0.0f, 0.0f }));

		body->SetLinearVelocity({ 1.0f, 0.0f, 0.0f });
		body->SetAngularVelocity({ 0.0f, 0.0f, 2.0f });

		CheckVector(body->GetVelocityAtPosition({ 10.0f, 1.0f, 0.0f }), -1.0f, 0.0f, 0.0f);

		body->SetCenterOfMass({ 0.0f, 1.0f, 0.0f });

		CheckVector(body->GetCenterOfMass(), 0.0f, 1.0f, 0.0f);
		CheckVector(body->GetVelocityAtPosition({ 10.0f, 1.0f, 0.0f }), 1.0f, 0.0f, 0.0f);
	}

	TEST_CASE("A center of mass set by hand decides whether a box tips")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world);

		PhysicsBodyDescription description = Describe(Box(), { -5.0f, 0.5f, 0.0f });
		description.centerOfMass = DirectX::XMFLOAT3{ 0.3f, 0.0f, 0.0f };
		const std::unique_ptr<PhysicsBody> standing = world->CreateBody(description);

		description.position.x = 5.0f;
		description.centerOfMass = DirectX::XMFLOAT3{ 1.0f, 0.0f, 0.0f };
		const std::unique_ptr<PhysicsBody> tipping = world->CreateBody(description);

		standing->SetMass(7.0f);
		CheckVector(standing->GetCenterOfMass(), 0.3f, 0.0f, 0.0f);

		Simulate(*world, 100);

		CHECK(std::fabs(standing->GetPose().rotation.z) < 0.01f);
		CHECK(std::fabs(tipping->GetPose().rotation.z) > 0.5f);
	}

	TEST_CASE("Damping slows a body down")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld(false);

		const std::unique_ptr<PhysicsBody> standard = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 5.0f }));
		CHECK(standard->GetLinearDamping() == 0.0f);
		CHECK(standard->GetAngularDamping() == doctest::Approx(0.05f));

		PhysicsBodyDescription description = Describe(Sphere());
		description.linearDamping = 1.0f;
		const std::unique_ptr<PhysicsBody> body = world->CreateBody(description);
		body->SetAngularDamping(2.0f);
		body->SetLinearVelocity({ 10.0f, 0.0f, 0.0f });
		body->SetAngularVelocity({ 0.0f, 10.0f, 0.0f });

		Simulate(*world, 50);

		CHECK(body->GetLinearVelocity().x == doctest::Approx(10.0f * std::pow(1.0f - step, 50.0f)).epsilon(0.01));
		CHECK(body->GetAngularVelocity().y == doctest::Approx(10.0f * std::pow(1.0f - 2.0f * step, 50.0f)).epsilon(0.01));
	}

	TEST_CASE("Locked axes keep a body from moving along them")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld(false);

		bool PhysicsAxisLock::* const axes[] = { &PhysicsAxisLock::linearX, &PhysicsAxisLock::linearY, &PhysicsAxisLock::linearZ, &PhysicsAxisLock::angularX, &PhysicsAxisLock::angularY, &PhysicsAxisLock::angularZ };

		for (int axis = 0; axis < 6; axis++)
		{
			PhysicsBodyDescription description = Describe(Sphere(), { static_cast<float>(axis) * 5.0f, 0.0f, 0.0f });
			description.angularDamping = 0.0f;
			description.lockedAxes.*axes[axis] = true;

			const std::unique_ptr<PhysicsBody> body = world->CreateBody(description);

			for (int other = 0; other < 6; other++)
				CHECK(body->GetLockedAxes().*axes[other] == (other == axis));

			body->AddImpulse({ 1.0f, 1.0f, 1.0f });
			body->AddAngularImpulse({ 0.1f, 0.1f, 0.1f });
			Simulate(*world, 1);

			const DirectX::XMFLOAT3 linear = body->GetLinearVelocity();
			const DirectX::XMFLOAT3 angular = body->GetAngularVelocity();
			const float values[] = { linear.x, linear.y, linear.z, angular.x, angular.y, angular.z };
			const float free[] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };

			for (int other = 0; other < 6; other++)
				CHECK(values[other] == doctest::Approx(other == axis ? 0.0f : free[other]));
		}
	}

	TEST_CASE("Gravity and unlocked axes wake a sleeping body")
	{
		const std::unique_ptr<PhysicsWorld> world = CreateWorld();

		PhysicsBodyDescription description = Describe(Sphere(), { 0.0f, 10.0f, 0.0f });
		description.gravityEnabled = false;
		const std::unique_ptr<PhysicsBody> floating = world->CreateBody(description);

		description.gravityEnabled = true;
		description.position.x = 5.0f;
		description.lockedAxes.linearY = true;
		const std::unique_ptr<PhysicsBody> held = world->CreateBody(description);

		Simulate(*world, 100);

		CHECK_FALSE(floating->GetGravityEnabled());
		CHECK(floating->IsSleeping());
		CHECK(held->IsSleeping());
		CHECK(floating->GetPose().position.y == doctest::Approx(10.0f));
		CHECK(held->GetPose().position.y == doctest::Approx(10.0f));

		floating->SetGravityEnabled(true);
		held->SetLockedAxes({});

		CHECK_FALSE(floating->IsSleeping());
		CHECK_FALSE(held->IsSleeping());

		Simulate(*world, 25);

		CHECK(floating->GetPose().position.y < 9.0f);
		CHECK(held->GetPose().position.y < 9.0f);
	}

	TEST_CASE("Body functions follow the motion type")
	{
		std::unique_ptr<PhysicsWorld> world = CreateWorld();
		const std::unique_ptr<PhysicsBody> ground = CreateGround(*world);

		CHECK(ground->GetMass() == 0.0f);
		CHECK(ground->IsSleeping());
		CHECK_FALSE(ground->GetGravityEnabled());
		CheckVector(ground->GetVelocityAtPosition({ 1.0f, 0.0f, 0.0f }), 0.0f, 0.0f, 0.0f);
		CHECK_THROWS(ground->SetMass(1.0f));
		CHECK_THROWS(ground->SetCenterOfMass({ 0.0f, 0.0f, 0.0f }));
		CHECK_THROWS(ground->SetLockedAxes({}));
		CHECK_THROWS(ground->SetGravityEnabled(true));
		CHECK_THROWS(ground->AddTorque({ 1.0f, 0.0f, 0.0f }));
		CHECK_THROWS(ground->WakeUp());

		PhysicsBodyDescription description = Describe(Sphere(), { 0.0f, 5.0f, 0.0f });
		description.motionType = PhysicsMotionType::Kinematic;
		const std::unique_ptr<PhysicsBody> kinematic = world->CreateBody(description);

		CHECK_THROWS(kinematic->AddForceAtPosition({ 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }));
		CHECK_THROWS(kinematic->AddAngularImpulse({ 1.0f, 0.0f, 0.0f }));
		CHECK_THROWS(kinematic->WakeUp());
		CHECK_NOTHROW(kinematic->SetCenterOfMass({ 0.0f, 0.1f, 0.0f }));
		CHECK_NOTHROW(kinematic->SetGravityEnabled(false));
		CHECK_NOTHROW(kinematic->SetGravityEnabled(true));

		const std::unique_ptr<PhysicsBody> body = world->CreateBody(Describe(Sphere(), { 5.0f, 5.0f, 0.0f }));
		CHECK_THROWS(body->SetMass(0.0f));
		CHECK_THROWS(body->SetLinearDamping(-1.0f));
		CHECK_THROWS(body->SetAngularDamping(std::nanf("")));
		CHECK_THROWS(body->AddTorque({ std::nanf(""), 0.0f, 0.0f }));

		description = Describe(Sphere());
		description.linearDamping = -1.0f;
		CHECK_THROWS(world->CreateBody(description));

		world.reset();

		CHECK_THROWS(body->GetMass());
		CHECK_THROWS(body->AddTorque({ 1.0f, 0.0f, 0.0f }));
		CHECK_THROWS(body->IsSleeping());
	}
}
