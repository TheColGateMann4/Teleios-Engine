// physics of entities in headless mode
#include "TestApplication.h"

#include "Physics/PhysicsShape.h"
#include "Scene/Components/PhysicsComponent.h"

#include <doctest/doctest.h>

namespace
{
	constexpr float radius = 0.5f;

	// box whose top is at y = 0
	Entity AddGround(TestApplication& application, unsigned int layer = 0)
	{
		const Entity ground = application.CreateEntityAt("Ground", { 0.0f, -0.5f, 0.0f });

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsBoxShape>(DirectX::XMFLOAT3{ 10.0f, 0.5f, 10.0f });
		description.motionType = PhysicsMotionType::Static;
		description.layer = layer;

		application.scene.AddPhysicsBody(ground, *application.physics, description);

		return ground;
	}

	Entity AddBall(TestApplication& application, DirectX::XMFLOAT3 position, unsigned int layer = 0)
	{
		const Entity ball = application.CreateEntityAt("Ball", position);

		PhysicsBodyDescription description;
		description.shape = std::make_shared<PhysicsSphereShape>(radius);
		description.motionType = PhysicsMotionType::Dynamic;
		description.layer = layer;

		application.scene.AddPhysicsBody(ball, *application.physics, description);

		return ball;
	}

	PhysicsBody& GetBody(TestApplication& application, Entity entity)
	{
		return *application.scene.GetRegistry().Get<PhysicsComponent>(entity).body;
	}

	void Simulate(TestApplication& application, float seconds)
	{
		for (float time = 0.0f; time < seconds; time += 0.02f)
			application.Step(0.02f);
	}
}

TEST_SUITE("Physics")
{
	TEST_CASE("A sphere falls and rests on a box")
	{
		TestApplication application;

		AddGround(application);
		const Entity ball = AddBall(application, { 0.0f, 3.0f, 0.0f });

		Simulate(application, 4.0f);

		CHECK(GetBody(application, ball).GetPose().position.y == doctest::Approx(radius).epsilon(0.05));
		CHECK(std::fabs(GetBody(application, ball).GetLinearVelocity().y) < 0.05f);

		// entity follows its body
		CHECK(application.GetTransform(ball).GetPosition().y == doctest::Approx(GetBody(application, ball).GetPose().position.y).epsilon(0.001));
		CHECK(application.GetTransform(ball).GetWorldPosition().y == doctest::Approx(radius).epsilon(0.05));
	}

	TEST_CASE("The body of a destroyed entity is gone")
	{
		TestApplication application;

		const Entity ball = AddBall(application, { 0.0f, 100.0f, 0.0f });
		application.Step(0.0f);

		CHECK(application.physics->OverlapSphere({ 0.0f, 100.0f, 0.0f }, radius).size() == 1);

		application.scene.DestroyEntity(ball);
		application.Step(0.0f);

		CHECK(application.physics->OverlapSphere({ 0.0f, 100.0f, 0.0f }, radius).empty());
	}

	TEST_CASE("A raycast leads back to the entity")
	{
		TestApplication application;

		const Entity ground = AddGround(application);
		const Entity ball = AddBall(application, { 0.0f, 2.0f, 0.0f });
		application.Step(0.0f);

		const std::optional<PhysicsRaycastHit> hit = application.physics->Raycast({ 0.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f);

		REQUIRE(hit.has_value());
		CHECK(Entity::FromUserData(hit->body->GetUserData()) == ball);
		CHECK(hit->distance == doctest::Approx(10.0f - 2.0f - radius).epsilon(0.001));

		const std::optional<PhysicsRaycastHit> beside = application.physics->Raycast({ 3.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f);

		REQUIRE(beside.has_value());
		CHECK(Entity::FromUserData(beside->body->GetUserData()) == ground);
	}

	TEST_CASE("Entities are interpolated between steps")
	{
		TestApplication application;

		const Entity ball = AddBall(application, { 0.0f, 100.0f, 0.0f });

		// gravity does not change the speed along X
		GetBody(application, ball).SetLinearVelocity({ 1.0f, 0.0f, 0.0f });

		// one step of 0.02 s and half of the next one
		application.Step(0.03f);

		CHECK(GetBody(application, ball).GetPose().position.x == doctest::Approx(0.02f).epsilon(0.01));
		CHECK(application.GetTransform(ball).GetPosition().x == doctest::Approx(0.01f).epsilon(0.01));

		// no step, only further along between the same two poses
		application.Step(0.005f);

		CHECK(application.GetTransform(ball).GetPosition().x == doctest::Approx(0.015f).epsilon(0.01));
	}

	TEST_CASE("Layers which don't collide pass through each other")
	{
		TestApplication application;
		application.physics->SetLayerCollision(1, 2, false);

		AddGround(application, 1);
		const Entity passing = AddBall(application, { -2.0f, 2.0f, 0.0f }, 2);
		const Entity resting = AddBall(application, { 2.0f, 2.0f, 0.0f }, 0);

		Simulate(application, 2.0f);

		CHECK(GetBody(application, passing).GetPose().position.y < -2.0f);
		CHECK(GetBody(application, resting).GetPose().position.y == doctest::Approx(radius).epsilon(0.05));
	}
}
