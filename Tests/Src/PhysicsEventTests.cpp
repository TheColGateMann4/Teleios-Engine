// trigger and contact events
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/PhysicsComponent.h"
#include "TestApplication.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>

namespace
{
	constexpr float step = 0.02f;

	void* Tag(std::uintptr_t number)
	{
		return reinterpret_cast<void*>(number);
	}

	std::uintptr_t Number(void* userData)
	{
		return reinterpret_cast<std::uintptr_t>(userData);
	}

	struct Log
	{
		std::vector<PhysicsTriggerEvent> triggers;
		std::vector<PhysicsContactEvent> contacts;

		void Listen(PhysicsWorld& world)
		{
			world.SetTriggerHandler([this](const PhysicsTriggerEvent& event) { triggers.push_back(event); });
			world.SetContactHandler([this](const PhysicsContactEvent& event) { contacts.push_back(event); });
		}

		void Clear()
		{
			triggers.clear();
			contacts.clear();
		}
	};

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

	std::shared_ptr<PhysicsShape> Sphere(float radius = 0.5f)
	{
		return std::make_shared<PhysicsSphereShape>(radius);
	}

	std::shared_ptr<PhysicsShape> Box(float x = 0.5f, float y = 0.5f, float z = 0.5f)
	{
		return std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ x, y, z });
	}

	// two boxes next to each other, 2 metres apart
	std::shared_ptr<PhysicsShape> Pair()
	{
		PhysicsCompoundPart left;
		left.shape = Box();
		left.position = { -1.0f, 0.0f, 0.0f };

		PhysicsCompoundPart right;
		right.shape = Box();
		right.position = { 1.0f, 0.0f, 0.0f };

		return std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{ left, right });
	}

	PhysicsBodyDescription Describe(std::shared_ptr<const PhysicsShape> shape, DirectX::XMFLOAT3 position, std::uintptr_t tag, PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.position = position;
		description.motionType = motionType;
		description.userData = Tag(tag);

		return description;
	}

	PhysicsBodyDescription DescribeTrigger(std::shared_ptr<const PhysicsShape> shape, DirectX::XMFLOAT3 position, std::uintptr_t tag, PhysicsMotionType motionType = PhysicsMotionType::Static)
	{
		PhysicsBodyDescription description = Describe(std::move(shape), position, tag, motionType);
		description.isTrigger = true;

		return description;
	}

	// box whose top is at y = 0, tag 100
	std::unique_ptr<PhysicsBody> CreateGround(PhysicsWorld& world, bool reportsContacts = false)
	{
		PhysicsBodyDescription description = Describe(Box(50.0f, 0.5f, 50.0f), { 0.0f, -0.5f, 0.0f }, 100, PhysicsMotionType::Static);
		description.reportsContacts = reportsContacts;

		return world.CreateBody(description);
	}

	std::unique_ptr<PhysicsBody> CreateReportingBox(PhysicsWorld& world, DirectX::XMFLOAT3 position, std::uintptr_t tag)
	{
		PhysicsBodyDescription description = Describe(Box(), position, tag);
		description.reportsContacts = true;

		return world.CreateBody(description);
	}

	// trigger of 2 x 2 x 2 metres at the origin with tag 1, and a sphere inside of it with tag 2
	struct Inside
	{
		std::unique_ptr<PhysicsWorld> world = CreateWorld(false);
		Log log;
		std::unique_ptr<PhysicsBody> trigger;
		std::unique_ptr<PhysicsBody> other;

		Inside()
		{
			log.Listen(*world);
			trigger = world->CreateBody(DescribeTrigger(Box(1.0f, 1.0f, 1.0f), { 0.0f, 0.0f, 0.0f }, 1));
			other = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2));
			Simulate(*world, 1);
		}
	};
}

TEST_SUITE("Physics")
{
	TEST_CASE("a body which falls through a static trigger enters and leaves once")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		const auto sphere = world->CreateBody(Describe(Sphere(), { 0.0f, 3.0f, 0.0f }, 2));

		Simulate(*world, 100);

		REQUIRE(log.triggers.size() == 2);
		CHECK(log.triggers[0].hasEntered);
		CHECK_FALSE(log.triggers[1].hasEntered);

		for (const PhysicsTriggerEvent& event : log.triggers)
		{
			CHECK(event.trigger == trigger.get());
			CHECK(event.other == sphere.get());
			CHECK(Number(event.triggerUserData) == 1);
			CHECK(Number(event.otherUserData) == 2);
		}

		CHECK(log.contacts.empty());
	}

	TEST_CASE("the trigger is named as such when it was created after the other body")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);

		const auto sphere = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2));
		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		Simulate(*world, 1);

		REQUIRE(log.triggers.size() == 1);
		CHECK(log.triggers[0].trigger == trigger.get());
		CHECK(log.triggers[0].other == sphere.get());
	}

	TEST_CASE("kinematic triggers notice moving, kinematic and static bodies")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);

		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { -5.0f, 0.0f, 0.0f }, 1, PhysicsMotionType::Kinematic));
		const auto dynamic = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2));
		const auto kinematic = world->CreateBody(Describe(Sphere(), { 3.0f, 0.0f, 0.0f }, 3, PhysicsMotionType::Kinematic));
		const auto fixed = world->CreateBody(Describe(Sphere(), { 6.0f, 0.0f, 0.0f }, 4, PhysicsMotionType::Static));

		for (int i = 1; i <= 150; i++)
		{
			trigger->SetKinematicTarget({ -5.0f + 0.1f * static_cast<float>(i), 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 1);
		}

		REQUIRE(log.triggers.size() == 6);

		for (std::size_t i = 0; i < 6; i++)
		{
			CHECK(log.triggers[i].hasEntered == (i % 2 == 0));
			CHECK(Number(log.triggers[i].otherUserData) == 2 + i / 2);
		}
	}

	TEST_CASE("moving triggers notice static bodies")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		const auto fixed = world->CreateBody(Describe(Box(), { 0.0f, 0.0f, 0.0f }, 2, PhysicsMotionType::Static));
		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 3.0f, 0.0f }, 1, PhysicsMotionType::Dynamic));

		Simulate(*world, 100);

		REQUIRE(log.triggers.size() == 2);
		CHECK(log.triggers[0].hasEntered);
		CHECK_FALSE(log.triggers[1].hasEntered);
	}

	TEST_CASE("triggers don't notice triggers, and resting bodies have no contacts with each other")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);

		const auto a = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		const auto b = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 2, PhysicsMotionType::Kinematic));
		const auto c = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 3, PhysicsMotionType::Dynamic));

		PhysicsBodyDescription description = Describe(Box(), { 10.0f, 0.0f, 0.0f }, 4, PhysicsMotionType::Static);
		description.reportsContacts = true;
		const auto fixed = world->CreateBody(description);

		description.motionType = PhysicsMotionType::Kinematic;
		const auto kinematic = world->CreateBody(description);
		const auto secondKinematic = world->CreateBody(description);

		Simulate(*world, 10);

		CHECK(log.triggers.empty());
		CHECK(log.contacts.empty());
	}

	TEST_CASE("layers which don't collide give no trigger events")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);
		world->SetLayerCollision(1, 2, false);

		PhysicsBodyDescription description = DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1);
		description.layer = 1;
		const auto trigger = world->CreateBody(description);

		description = Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2);
		description.layer = 2;
		const auto sphere = world->CreateBody(description);

		Simulate(*world, 5);

		CHECK(log.triggers.empty());
	}

	TEST_CASE("a compound body or trigger enters and leaves once")
	{
		for (const bool isTriggerCompound : { false, true })
		{
			CAPTURE(isTriggerCompound);

			const auto world = CreateWorld(false);
			Log log;
			log.Listen(*world);

			// large enough for both parts at once
			const auto trigger = world->CreateBody(DescribeTrigger(isTriggerCompound ? Pair() : Box(), { 0.0f, 0.0f, 0.0f }, 1));
			const auto body = world->CreateBody(Describe(isTriggerCompound ? Box() : Pair(), { -5.0f, 0.0f, 0.0f }, 2));
			body->SetLinearVelocity({ 5.0f, 0.0f, 0.0f });
			body->SetLinearDamping(0.0f);

			Simulate(*world, 110);

			// there is a gap of one metre between the parts, which the small box of 1 metre fills only just
			REQUIRE(log.triggers.size() >= 2);
			CHECK(log.triggers.front().hasEntered);
			CHECK_FALSE(log.triggers.back().hasEntered);
			CHECK(log.triggers.size() == 2);
		}
	}

	TEST_CASE("every body in a trigger has its own events")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);

		const auto trigger = world->CreateBody(DescribeTrigger(Box(5.0f, 5.0f, 5.0f), { 0.0f, 0.0f, 0.0f }, 1));
		std::vector<std::unique_ptr<PhysicsBody>> bodies;

		for (std::uintptr_t i = 0; i < 4; i++)
			bodies.push_back(world->CreateBody(Describe(Sphere(), { -3.0f + 2.0f * static_cast<float>(i), 0.0f, 0.0f }, 10 + i)));

		Simulate(*world, 1);
		REQUIRE(log.triggers.size() == 4);

		for (std::uintptr_t i = 0; i < 4; i++)
			CHECK(Number(log.triggers[i].otherUserData) == 10 + i);

		log.Clear();
		bodies[2]->SetPose({ 20.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		Simulate(*world, 1);

		REQUIRE(log.triggers.size() == 1);
		CHECK_FALSE(log.triggers[0].hasEntered);
		CHECK(log.triggers[0].other == bodies[2].get());
	}

	TEST_CASE("contacts are reported when one of the bodies asks for them")
	{
		for (int asking = 0; asking < 3; asking++)
		{
			CAPTURE(asking);

			const auto world = CreateWorld();
			Log log;
			log.Listen(*world);

			const auto ground = CreateGround(*world, asking == 1);
			PhysicsBodyDescription description = Describe(Box(), { 0.0f, 1.0f, 0.0f }, 2);
			description.reportsContacts = asking == 2;
			const auto box = world->CreateBody(description);

			Simulate(*world, 100);
			CHECK(log.contacts.size() == (asking == 0 ? 0 : 1));

			box->SetPose({ 0.0f, 5.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 1);

			if (asking == 0)
			{
				CHECK(log.contacts.empty());
				continue;
			}

			REQUIRE(log.contacts.size() == 2);
			CHECK(log.contacts[0].hasBegun);
			CHECK_FALSE(log.contacts[1].hasBegun);
			CHECK(log.contacts[1].impulse == 0.0f);

			for (const PhysicsContactEvent& event : log.contacts)
			{
				CHECK(event.bodyA == ground.get());
				CHECK(event.bodyB == box.get());
				CHECK(Number(event.userDataA) == 100);
				CHECK(Number(event.userDataB) == 2);
			}

			// from the box to the ground, which was created first
			CHECK(log.contacts[0].normal.y == doctest::Approx(-1.0f).epsilon(0.01));
			CHECK(log.contacts[0].point.x == doctest::Approx(0.0f).epsilon(0.05));
			CHECK(log.contacts[0].point.y == doctest::Approx(0.0f).epsilon(0.05));
			CHECK(log.contacts[0].point.z == doctest::Approx(0.0f).epsilon(0.05));
		}
	}

	TEST_CASE("the normal points from the second body to the first")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		const auto box = CreateReportingBox(*world, { 0.0f, 1.0f, 0.0f }, 2);
		const auto ground = CreateGround(*world);
		Simulate(*world, 100);

		REQUIRE(log.contacts.size() == 1);
		CHECK(log.contacts[0].bodyA == box.get());
		CHECK(log.contacts[0].normal.y == doctest::Approx(1.0f).epsilon(0.01));
	}

	TEST_CASE("a dropped box reports the impulse of its impact")
	{
		for (const float height : { 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 4.9f, 5.0f, 5.1f, 5.2f, 7.0f, 10.0f })
		{
			CAPTURE(height);

			const auto world = CreateWorld();
			Log log;
			log.Listen(*world);

			const auto ground = CreateGround(*world);
			PhysicsBodyDescription description = Describe(Box(), { 0.0f, 0.5f + height, 0.0f }, 2);
			description.reportsContacts = true;
			description.mass = 2.0f;
			const auto box = world->CreateBody(description);

			float speed = 0.0f;

			for (int i = 0; i < 150 && log.contacts.empty(); i++)
			{
				speed = -box->GetLinearVelocity().y;
				Simulate(*world, 1);
			}

			REQUIRE(log.contacts.size() == 1);
			MESSAGE("height " << height << " expected " << 2.0f * speed << " reported " << log.contacts[0].impulse);
			CHECK(log.contacts[0].impulse > 2.0f * speed * 0.9f);
			CHECK(log.contacts[0].impulse < 2.0f * speed * 1.2f);
		}
	}

	TEST_CASE("the impulse of two bodies, and of a kinematic body which hits one")
	{
		for (int i = 0; i < 8; i++)
		{
			const float distance = 2.0f + 0.03f * static_cast<float>(i);
			CAPTURE(distance);

			const auto world = CreateWorld(false);
			Log log;
			log.Listen(*world);

			PhysicsBodyDescription description = Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 1);
			description.reportsContacts = true;
			description.linearDamping = 0.0f;
			description.mass = 3.0f;
			const auto first = world->CreateBody(description);

			description.position = { distance, 0.0f, 0.0f };
			description.mass = 1.0f;
			const auto second = world->CreateBody(description);
			second->SetLinearVelocity({ -8.0f, 0.0f, 0.0f });

			description.position = { 0.0f, 10.0f, 0.0f };
			const auto hit = world->CreateBody(description);

			description.position = { -distance, 10.0f, 0.0f };
			description.motionType = PhysicsMotionType::Kinematic;
			const auto paddle = world->CreateBody(description);

			for (int frame = 1; frame <= 20; frame++)
			{
				paddle->SetKinematicTarget({ -distance + 0.16f * static_cast<float>(frame), 10.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
				Simulate(*world, 1);
			}

			std::erase_if(log.contacts, [](const PhysicsContactEvent& event) { return !event.hasBegun; });
			REQUIRE(log.contacts.size() == 2);

			for (const PhysicsContactEvent& event : log.contacts)
			{
				// 3 kg with 1 kg, and the paddle which takes all the momentum
				const float expected = event.bodyA == first.get() ? 0.75f * 8.0f : 1.0f * 8.0f;
				MESSAGE("expected " << expected << " reported " << event.impulse);
				CHECK(event.impulse == doctest::Approx(expected).epsilon(0.1));
			}
		}
	}

	TEST_CASE("filtering again does not keep touches which are gone")
	{
		const auto world = CreateWorld(false);
		Log log;
		log.Listen(*world);

		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		const auto sphere = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2));
		const auto ground = CreateGround(*world);
		const auto box = CreateReportingBox(*world, { 10.0f, 0.49f, 0.0f }, 3);
		Simulate(*world, 1);
		log.Clear();

		world->SetLayerCollision(3, 4, false);
		sphere->SetPose({ 30.0f, 3.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		box->SetPose({ 10.0f, 5.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		Simulate(*world, 2);

		REQUIRE(log.triggers.size() == 1);
		CHECK_FALSE(log.triggers[0].hasEntered);
		REQUIRE(log.contacts.size() == 1);
		CHECK_FALSE(log.contacts[0].hasBegun);
	}

	TEST_CASE("contacts of compound bodies begin and end once")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		const auto ground = CreateGround(*world);
		PhysicsBodyDescription description = Describe(Pair(), { 0.0f, 1.0f, 0.0f }, 2);
		description.reportsContacts = true;
		const auto body = world->CreateBody(description);

		Simulate(*world, 100);
		REQUIRE(log.contacts.size() == 1);

		// one part stays on a narrow ground, then none
		body->SetPose({ 50.5f, 0.5f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		Simulate(*world, 1);
		CHECK(log.contacts.size() == 1);

		body->SetPose({ 0.0f, 5.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		Simulate(*world, 1);
		REQUIRE(log.contacts.size() == 2);
		CHECK_FALSE(log.contacts[1].hasBegun);
	}

	TEST_CASE("destroying one of a pair gives the other its event with the user data of the destroyed one")
	{
		for (const bool destroyTrigger : { false, true })
		{
			CAPTURE(destroyTrigger);

			Inside inside;
			REQUIRE(inside.log.triggers.size() == 1);
			inside.log.Clear();

			(destroyTrigger ? inside.trigger : inside.other).reset();
			CHECK(inside.log.triggers.empty());

			Simulate(*inside.world, 1);

			REQUIRE(inside.log.triggers.size() == 1);
			const PhysicsTriggerEvent& event = inside.log.triggers[0];
			CHECK_FALSE(event.hasEntered);
			CHECK(event.trigger == inside.trigger.get());
			CHECK(event.other == inside.other.get());
			CHECK(Number(event.triggerUserData) == 1);
			CHECK(Number(event.otherUserData) == 2);

			Simulate(*inside.world, 3);
			CHECK(inside.log.triggers.size() == 1);
		}

		// both
		Inside inside;
		inside.log.Clear();
		inside.trigger.reset();
		inside.other.reset();
		Simulate(*inside.world, 3);
		CHECK(inside.log.triggers.empty());
	}

	TEST_CASE("destroying a touching body ends the contact")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		auto ground = CreateGround(*world);
		auto box = CreateReportingBox(*world, { 0.0f, 0.5f, 0.0f }, 2);
		Simulate(*world, 100);
		REQUIRE(log.contacts.size() == 1);

		ground.reset();
		Simulate(*world, 1);

		REQUIRE(log.contacts.size() == 2);
		CHECK_FALSE(log.contacts[1].hasBegun);
		CHECK(log.contacts[1].bodyA == nullptr);
		CHECK(log.contacts[1].bodyB == box.get());
		CHECK(Number(log.contacts[1].userDataA) == 100);

		// a new body at the old place begins a contact of its own
		ground = CreateGround(*world);
		Simulate(*world, 5);
		REQUIRE(log.contacts.size() == 3);
		CHECK(log.contacts[2].hasBegun);

		ground.reset();
		box.reset();
		Simulate(*world, 3);
		CHECK(log.contacts.size() == 3);
	}

	TEST_CASE("handlers may destroy bodies, waiting events lose their pointers")
	{
		// three bodies enter a trigger in one step, the first event destroys some of them
		for (int variant = 0; variant < 3; variant++)
		{
			CAPTURE(variant);

			const auto world = CreateWorld(false);
			auto trigger = world->CreateBody(DescribeTrigger(Box(5.0f, 5.0f, 5.0f), { 0.0f, 0.0f, 0.0f }, 1));
			auto first = world->CreateBody(Describe(Sphere(), { -2.0f, 0.0f, 0.0f }, 2));
			auto second = world->CreateBody(Describe(Sphere(), { 2.0f, 0.0f, 0.0f }, 3));

			std::vector<PhysicsTriggerEvent> events;

			world->SetTriggerHandler([&](const PhysicsTriggerEvent& event)
				{
					events.push_back(event);

					if (events.size() > 1)
						return;

					if (variant == 0)
						second.reset();
					else if (variant == 1)
						trigger.reset();
					else
					{
						trigger.reset();
						second.reset();
					}
				});

			Simulate(*world, 1);

			if (variant == 0)
			{
				// entered of both, then left of the second in the same round
				REQUIRE(events.size() == 3);
				CHECK(events[1].hasEntered);
				CHECK(events[1].other == nullptr);
				CHECK(Number(events[1].otherUserData) == 3);
				CHECK_FALSE(events[2].hasEntered);
				CHECK(events[2].other == nullptr);
				CHECK(events[2].trigger == trigger.get());
			}
			else if (variant == 1)
			{
				REQUIRE(events.size() == 4);
				CHECK(events[1].hasEntered);
				CHECK(events[1].trigger == nullptr);
				CHECK(events[1].other == second.get());
				CHECK_FALSE(events[2].hasEntered);
				CHECK_FALSE(events[3].hasEntered);
				CHECK(events[2].other == first.get());
				CHECK(events[3].other == second.get());
			}
			else
			{
				// nothing is left to tell about the second body
				REQUIRE(events.size() == 2);
				CHECK_FALSE(events[1].hasEntered);
				CHECK(events[1].other == first.get());
				CHECK(events[1].trigger == nullptr);
			}

			const std::size_t count = events.size();
			Simulate(*world, 3);
			CHECK(events.size() == count);
		}
	}

	TEST_CASE("handlers may destroy and create touching bodies")
	{
		const auto world = CreateWorld();
		const auto ground = CreateGround(*world);
		auto box = CreateReportingBox(*world, { 0.0f, 1.0f, 0.0f }, 2);
		std::unique_ptr<PhysicsBody> next;
		std::vector<PhysicsContactEvent> events;

		world->SetContactHandler([&](const PhysicsContactEvent& event)
			{
				events.push_back(event);

				if (events.size() == 1)
				{
					box.reset();
					next = CreateReportingBox(*world, { 0.0f, 1.0f, 0.0f }, 3);
					next->AddImpulse({ 0.0f, -1.0f, 0.0f });
				}
			});

		Simulate(*world, 100);

		REQUIRE(events.size() == 3);
		CHECK_FALSE(events[1].hasBegun);
		CHECK(events[1].bodyB == nullptr);
		CHECK(events[2].hasBegun);
		CHECK(events[2].bodyB == next.get());
	}

	TEST_CASE("events are delivered between the steps of one update")
	{
		const auto world = CreateWorld(false);
		const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		const auto sphere = world->CreateBody(Describe(Sphere(), { -1.5f, 0.0f, 0.0f }, 2));
		sphere->SetLinearVelocity({ 10.0f, 0.0f, 0.0f });
		sphere->SetLinearDamping(0.0f);

		int steps = 0;
		std::vector<int> eventSteps;
		world->SetTriggerHandler([&](const PhysicsTriggerEvent&) { eventSteps.push_back(steps); });

		world->Update(step * 16.0f, [&](float) { steps++; });

		REQUIRE(eventSteps.size() == 2);
		CHECK(eventSteps[0] < eventSteps[1]);
		CHECK(eventSteps[1] < steps);
	}

	TEST_CASE("teleporting out of a trigger leaves it")
	{
		for (int variant = 0; variant < 4; variant++)
		{
			CAPTURE(variant);

			const auto world = CreateWorld(false);
			Log log;
			log.Listen(*world);

			// static trigger with dynamic, sleeping and kinematic bodies, and one which moves itself
			const auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
			const auto body = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2, variant == 2 ? PhysicsMotionType::Kinematic : PhysicsMotionType::Dynamic));

			Simulate(*world, variant == 1 ? 100 : 2);

			if (variant != 2)
				CHECK(body->IsSleeping() == (variant == 1));

			REQUIRE(log.triggers.size() == 1);

			PhysicsBody& moved = variant == 3 ? *trigger : *body;
			moved.SetPose({ 10.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 2);

			REQUIRE(log.triggers.size() == 2);
			CHECK_FALSE(log.triggers[1].hasEntered);

			moved.SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 2);
			CHECK(log.triggers.size() == 3);
		}
	}

	TEST_CASE("falling asleep gives nothing")
	{
		const auto world = CreateWorld();
		Log log;
		log.Listen(*world);

		const auto ground = CreateGround(*world);
		const auto trigger = world->CreateBody(DescribeTrigger(Box(2.0f, 2.0f, 2.0f), { 0.0f, 0.0f, 0.0f }, 1));
		const auto lower = CreateReportingBox(*world, { 0.0f, 0.5f, 0.0f }, 2);
		const auto upper = CreateReportingBox(*world, { 0.0f, 1.5f, 0.0f }, 3);

		Simulate(*world, 5);
		const std::size_t triggers = log.triggers.size();
		const std::size_t contacts = log.contacts.size();
		CHECK(triggers == 2); // both boxes, the static trigger doesn't notice the static ground
		CHECK(contacts == 2);

		Simulate(*world, 300);
		CHECK(upper->IsSleeping());

		upper->WakeUp();
		Simulate(*world, 100);

		CHECK(log.triggers.size() == triggers);
		CHECK(log.contacts.size() == contacts);
	}

	TEST_CASE("turning a layer pair off ends its events, and others are not disturbed")
	{
		for (const bool isAsleep : { false, true })
		{
			CAPTURE(isAsleep);

			const auto world = CreateWorld();
			Log log;
			log.Listen(*world);

			const auto ground = CreateGround(*world);

			PhysicsBodyDescription description = DescribeTrigger(Box(), { 0.0f, 0.5f, 0.0f }, 1);
			description.layer = 1;
			const auto trigger = world->CreateBody(description);

			description = Describe(Box(), { 0.0f, 0.5f, 0.0f }, 2);
			description.layer = 2;
			description.reportsContacts = true;
			const auto box = world->CreateBody(description);

			description.position = { 10.0f, 0.5f, 0.0f };
			description.motionType = PhysicsMotionType::Kinematic;
			description.userData = Tag(3);
			const auto kinematic = world->CreateBody(description);
			const auto second = world->CreateBody(DescribeTrigger(Box(), { 10.0f, 0.5f, 0.0f }, 4));
			const auto third = world->CreateBody(DescribeTrigger(Box(), { 10.0f, 0.5f, 0.0f }, 5, PhysicsMotionType::Kinematic));

			Simulate(*world, isAsleep ? 200 : 5);
			CHECK(box->IsSleeping() == isAsleep);
			log.Clear();

			world->SetLayerCollision(3, 4, false);
			Simulate(*world, 5);
			CHECK(log.triggers.empty());
			CHECK(log.contacts.empty());

			// off and on again before a step
			world->SetLayerCollision(1, 2, false);
			world->SetLayerCollision(1, 2, true);
			Simulate(*world, 5);
			CHECK(log.triggers.empty());
			CHECK(log.contacts.empty());

			world->SetLayerCollision(1, 2, false);
			Simulate(*world, 5);
			REQUIRE(log.triggers.size() == 1);
			CHECK_FALSE(log.triggers[0].hasEntered);
			CHECK(Number(log.triggers[0].otherUserData) == 2);
			CHECK(log.contacts.empty());

			world->SetLayerCollision(1, 2, true);
			Simulate(*world, 5);
			REQUIRE(log.triggers.size() == 2);
			CHECK(log.triggers[1].hasEntered);
			log.Clear();

			// the ground is on layer 0, both boxes on layer 2
			world->SetLayerCollision(0, 2, false);
			Simulate(*world, 1);
			REQUIRE(log.contacts.size() == 1);
			CHECK_FALSE(log.contacts[0].hasBegun);

			// and the kinematic one leaves both triggers, which are on layer 0 too
			CHECK(log.triggers.size() == 2);

			log.Clear();
			world->SetLayerCollision(2, 0, true);
			world->SetLayerCollision(2, 2, false);
			Simulate(*world, 1);
			log.Clear();

			// pairs still report their end after all of this
			kinematic->SetPose({ 20.0f, 0.5f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			box->SetPose({ -20.0f, 5.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			Simulate(*world, 1);
			CHECK(std::count_if(log.triggers.begin(), log.triggers.end(), [](const PhysicsTriggerEvent& event) { return !event.hasEntered; }) == 3);
		}
	}

	TEST_CASE("a handler which throws keeps the other events for the next step")
	{
		const auto world = CreateWorld(false);
		const auto trigger = world->CreateBody(DescribeTrigger(Box(5.0f, 5.0f, 5.0f), { 0.0f, 0.0f, 0.0f }, 1));
		const auto first = world->CreateBody(Describe(Sphere(), { -2.0f, 0.0f, 0.0f }, 2));
		const auto second = world->CreateBody(Describe(Sphere(), { 2.0f, 0.0f, 0.0f }, 3));

		std::vector<std::uintptr_t> entered;
		world->SetTriggerHandler([&](const PhysicsTriggerEvent& event)
			{
				entered.push_back(Number(event.otherUserData));

				if (entered.size() == 1)
					throw std::runtime_error("handler");
			});

		int steps = 0;
		const auto count = [&](float) { steps++; };

		CHECK_THROWS_WITH(world->Update(step * 3.5f, count), "handler");
		CHECK(steps == 1);
		CHECK(entered == std::vector<std::uintptr_t>{ 2 });
		CHECK(world->GetInterpolationAlpha() < 1.0f);

		// the two and a half steps which are left
		world->Update(0.0f, count);
		CHECK(steps == 3);
		CHECK(entered == std::vector<std::uintptr_t>{ 2, 3 });
		CHECK(world->GetInterpolationAlpha() == doctest::Approx(0.5f));
	}

	TEST_CASE("handlers can't update the world, but may replace and remove handlers")
	{
		const auto world = CreateWorld(false);
		const auto trigger = world->CreateBody(DescribeTrigger(Box(5.0f, 5.0f, 5.0f), { 0.0f, 0.0f, 0.0f }, 1));
		std::vector<std::unique_ptr<PhysicsBody>> bodies;

		for (std::uintptr_t i = 0; i < 3; i++)
			bodies.push_back(world->CreateBody(Describe(Sphere(), { -3.0f + 2.0f * static_cast<float>(i), 0.0f, 0.0f }, 10 + i)));

		std::vector<int> calls;

		world->SetTriggerHandler([&, number = 1](const PhysicsTriggerEvent&)
			{
				CHECK_THROWS(world->Update(step));

				world->SetTriggerHandler([&](const PhysicsTriggerEvent&)
					{
						calls.push_back(2);
						world->SetTriggerHandler({});
					});

				calls.push_back(number); // the replaced handler is still alive
			});

		Simulate(*world, 2);
		CHECK(calls == std::vector<int>{ 1, 2 });
	}

	TEST_CASE("events come in the same order in every run")
	{
		const auto run = []()
			{
				const auto world = CreateWorld();
				std::vector<std::uintptr_t> order;

				world->SetContactHandler([&](const PhysicsContactEvent& event)
					{
						order.push_back(Number(event.userDataA) * 1000 + Number(event.userDataB) * 2 + (event.hasBegun ? 1 : 0));
					});

				const auto ground = CreateGround(*world);
				std::vector<std::unique_ptr<PhysicsBody>> boxes;

				for (std::uintptr_t i = 0; i < 60; i++)
					boxes.push_back(CreateReportingBox(*world, { static_cast<float>(i % 4) * 0.7f, 1.0f + static_cast<float>(i / 4) * 1.1f, 0.0f }, i + 1));

				Simulate(*world, 200);
				boxes.erase(boxes.begin() + 5);
				Simulate(*world, 50);

				return order;
			};

		const std::vector<std::uintptr_t> first = run();

		CHECK(first.size() > 60);
		CHECK(run() == first);
	}

	TEST_CASE("a world which is destroyed first gives no events")
	{
		Inside inside;
		inside.log.Clear();

		inside.world.reset();
		inside.trigger.reset();
		inside.other.reset();

		CHECK(inside.log.triggers.empty());

		// waiting events, and a handler which owns a body
		auto world = CreateWorld(false);
		auto trigger = world->CreateBody(DescribeTrigger(Box(), { 0.0f, 0.0f, 0.0f }, 1));
		std::shared_ptr<PhysicsBody> body = world->CreateBody(Describe(Sphere(), { 0.0f, 0.0f, 0.0f }, 2));
		world->SetTriggerHandler([body](const PhysicsTriggerEvent&) {});
		Simulate(*world, 1);
		body.reset();
		trigger.reset();
		world.reset();
	}

	TEST_CASE("an entity which is destroyed inside of a trigger leaves it")
	{
		TestApplication application;
		Entity zone;
		Entity visitor;
		std::vector<PhysicsTriggerEvent> events;

		application.initializeScene = [&]()
			{
				zone = application.CreateEntityAt("zone", { 0.0f, 0.0f, 0.0f });
				application.scene.AddPhysicsBody(zone, *application.physics, DescribeTrigger(Box(), {}, 0));

				visitor = application.CreateEntityAt("visitor", { 0.0f, 0.0f, 0.0f });
				application.scene.AddPhysicsBody(visitor, *application.physics, Describe(Sphere(), {}, 0));

				application.physics->SetTriggerHandler([&](const PhysicsTriggerEvent& event)
					{
						events.push_back(event);

						if (event.hasEntered)
							application.scene.DestroyEntity(Entity::FromUserData(event.otherUserData));
					});
			};

		application.Initialize();

		for (int i = 0; i < 5; i++)
			application.Step(step);

		CHECK_FALSE(application.scene.IsAlive(visitor));
		REQUIRE(events.size() == 2);
		CHECK_FALSE(events[1].hasEntered);
		CHECK(events[1].other == nullptr);
		CHECK(Entity::FromUserData(events[1].otherUserData) == visitor);
		CHECK(Entity::FromUserData(events[1].triggerUserData) == zone);
	}
}
