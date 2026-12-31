// joints: limits, motors, springs, breaking and lifetime
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <stdexcept>

using namespace DirectX;

namespace
{
	constexpr float step = 0.02f;

	std::unique_ptr<PhysicsWorld> CreateWorld(bool withGravity = false)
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
		return std::make_shared<PhysicsBoxShape>(XMFLOAT3{ x, y, z });
	}

	// without damping, so speeds can be calculated
	std::unique_ptr<PhysicsBody> CreateBody(PhysicsWorld& world, std::shared_ptr<PhysicsShape> shape, XMFLOAT3 position, float mass = 1.0f, PhysicsMotionType motionType = PhysicsMotionType::Dynamic)
	{
		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.position = position;
		description.motionType = motionType;
		description.mass = mass;
		description.angularDamping = 0.0f;

		return world.CreateBody(description);
	}

	template<class Description>
	Description Join(PhysicsBody* bodyA, PhysicsBody* bodyB, XMFLOAT3 anchor, XMFLOAT3 axis = { 0.0f, 1.0f, 0.0f })
	{
		Description description;
		description.bodyA = bodyA;
		description.bodyB = bodyB;
		description.anchor = anchor;
		description.axis = axis;

		return description;
	}

	// point of a body given in its local space
	XMVECTOR ToWorld(const PhysicsBody& body, XMFLOAT3 local)
	{
		const PhysicsPose pose = body.GetPose();

		return XMVectorAdd(XMVector3Rotate(XMLoadFloat3(&local), XMLoadFloat4(&pose.rotation)), XMLoadFloat3(&pose.position));
	}

	float Distance(XMVECTOR a, XMVECTOR b)
	{
		return XMVectorGetX(XMVector3Length(XMVectorSubtract(a, b)));
	}

	struct ChainStretch
	{
		float total = 0.0f; // sum of the gaps at the joints, as part of the length
		float largestGap = 0.0f;
	};

	// 10 links of 0.2 metres and 0.5 kg with a ball at the end, from the origin along the direction. Worst of 10 seconds
	ChainStretch SimulateChain(PhysicsWorld& world, float ballMass, XMFLOAT3 direction)
	{
		constexpr std::size_t linkCount = 10;
		constexpr float linkLength = 0.2f;
		constexpr float ballRadius = 0.25f;

		const auto along = [&](float distance)
			{
				return XMFLOAT3{ direction.x * distance, direction.y * distance, direction.z * distance };
			};

		std::vector<std::unique_ptr<PhysicsBody>> bodies;
		std::vector<std::unique_ptr<PhysicsBallJoint>> joints;
		std::vector<std::pair<XMFLOAT3, XMFLOAT3>> anchors; // local to the body before and after the joint

		const auto link = Box(
			direction.x != 0.0f ? linkLength / 2 : 0.03f,
			direction.y != 0.0f ? linkLength / 2 : 0.03f,
			0.03f);

		for (std::size_t i = 0; i < linkCount; i++)
			bodies.push_back(CreateBody(world, link, along((static_cast<float>(i) + 0.5f) * linkLength), 0.5f));

		const float end = linkCount * linkLength;
		bodies.push_back(CreateBody(world, Sphere(ballRadius), along(end + ballRadius), ballMass));

		for (std::size_t i = 0; i <= linkCount; i++)
		{
			PhysicsBody* pBefore = i == 0 ? nullptr : bodies[i - 1].get();
			joints.push_back(world.CreateBallJoint(Join<PhysicsBallJointDescription>(bodies[i].get(), pBefore, along(static_cast<float>(i) * linkLength))));

			anchors.push_back({ along(linkLength / 2), along(i == linkCount ? -ballRadius : -linkLength / 2) });
		}

		ChainStretch result;

		for (int i = 0; i < 500; i++)
		{
			world.Update(step);

			float gaps = 0.0f;

			for (std::size_t joint = 0; joint <= linkCount; joint++)
			{
				const XMVECTOR before = joint == 0 ? XMVectorZero() : ToWorld(*bodies[joint - 1], anchors[joint].first);
				const float gap = Distance(before, ToWorld(*bodies[joint], anchors[joint].second));

				gaps += gap;
				result.largestGap = std::max(result.largestGap, gap);
			}

			result.total = std::max(result.total, gaps / end);
		}

		return result;
	}
}

TEST_SUITE("Physics")
{
	TEST_CASE("Hinge joint swings like a physical pendulum")
	{
		const auto world = CreateWorld(true);

		// rod of 1 metre which hangs at its upper end
		const auto rod = CreateBody(*world, Box(0.05f, 0.5f, 0.05f), { 0.0f, -0.5f, 0.0f });
		const auto joint = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(rod.get(), nullptr, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }));

		CHECK(joint->GetType() == PhysicsJointType::Hinge);
		CHECK(joint->GetBodyA() == rod.get());
		CHECK(joint->GetBodyB() == nullptr);
		CHECK(joint->GetAngle() == doctest::Approx(0.0f));

		// a push at the lower end to the positive side of x turns it positively around z
		rod->AddImpulseAtPosition({ 0.15f, 0.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });

		float previous = 0.0f;
		float largestError = 0.0f;
		std::vector<float> crossings;

		for (int i = 0; i < 500; i++)
		{
			world->Update(step);

			const float angle = joint->GetAngle();

			if (i == 5)
			{
				CHECK(angle > 0.0f);

				const XMVECTOR expected = XMQuaternionRotationAxis(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), angle);
				const PhysicsPose pose = rod->GetPose();

				CHECK(pose.rotation.z == doctest::Approx(XMVectorGetZ(expected)).epsilon(0.001));
			}

			largestError = std::max(largestError, Distance(ToWorld(*rod, { 0.0f, 0.5f, 0.0f }), XMVectorZero()));

			if (previous < 0.0f && angle >= 0.0f)
				crossings.push_back((static_cast<float>(i) - angle / (angle - previous)) * step);

			previous = angle;
		}

		REQUIRE(crossings.size() >= 4);

		// inertia around the end is (1 + 0.1 * 0.1) / 12 + 0.25, so the period is 2 pi sqrt(0.33417 / (9.81 * 0.5))
		const float period = (crossings.back() - crossings.front()) / static_cast<float>(crossings.size() - 1);
		MESSAGE("pendulum period: " << period << " s, anchor error: " << largestError << " m");

		CHECK(period == doctest::Approx(1.640f).epsilon(0.01));
		CHECK(largestError < 0.005f);
	}

	TEST_CASE("Slider joint moves only along its tilted axis")
	{
		const auto world = CreateWorld(true);
		const auto box = CreateBody(*world, Box(), { 1.0f, 2.0f, 3.0f });
		const auto joint = world->CreateSliderJoint(Join<PhysicsSliderJointDescription>(box.get(), nullptr, { 1.0f, 2.0f, 3.0f }, { 1.0f, 1.0f, 0.0f }));

		Simulate(*world, 25);

		// gravity along the axis is -9.81 / sqrt(2), steps of 0.02 s reach 25 * 26 / 2 of acceleration * 0.02^2
		CHECK(joint->GetPosition() == doctest::Approx(-0.9018f).epsilon(0.01));

		const PhysicsPose pose = box->GetPose();
		const float along = -0.9018f / std::sqrt(2.0f);

		CHECK(pose.position.x == doctest::Approx(1.0f + along).epsilon(0.01));
		CHECK(pose.position.y == doctest::Approx(2.0f + along).epsilon(0.01));
		CHECK(pose.position.z == doctest::Approx(3.0f).epsilon(0.001));
		CHECK(std::abs(pose.rotation.w) == doctest::Approx(1.0f));
	}

	TEST_CASE("Fixed joint keeps the bodies in their places")
	{
		const auto world = CreateWorld(true);

		const auto held = CreateBody(*world, Box(), { 2.0f, 0.0f, 0.0f });
		const auto toWorld = world->CreateFixedJoint(Join<PhysicsFixedJointDescription>(held.get(), nullptr, { 0.0f, 0.0f, 0.0f }));

		const auto first = CreateBody(*world, Box(), { 10.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Sphere(), { 12.0f, 0.0f, 0.0f }, 3.0f);
		const auto toBody = world->CreateFixedJoint(Join<PhysicsFixedJointDescription>(first.get(), second.get(), { 11.0f, 0.0f, 0.0f }));

		first->SetAngularVelocity({ 0.0f, 0.0f, 1.0f });
		Simulate(*world, 50);

		CHECK(Distance(ToWorld(*held, { 0.0f, 0.0f, 0.0f }), XMVectorSet(2.0f, 0.0f, 0.0f, 0.0f)) < 0.01f);

		CHECK(Distance(ToWorld(*first, { 1.0f, 0.0f, 0.0f }), ToWorld(*second, { -1.0f, 0.0f, 0.0f })) < 0.02f);
		CHECK(Distance(ToWorld(*first, { 0.0f, 0.0f, 0.0f }), ToWorld(*second, { 0.0f, 0.0f, 0.0f })) == doctest::Approx(2.0f).epsilon(0.01));
		CHECK(second->GetPose().position.y < -3.0f);
	}

	TEST_CASE("Angle of a hinge joint is that of A relative to B")
	{
		const auto world = CreateWorld();
		const auto first = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Sphere(), { 0.0f, 2.0f, 0.0f });
		const auto joint = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(first.get(), second.get(), { 0.0f, 1.0f, 0.0f }));

		// only B turns, so A turns backwards against it
		second->SetAngularVelocity({ 0.0f, 1.0f, 0.0f });
		Simulate(*world, 10);

		CHECK(joint->GetAngle() == doctest::Approx(-0.2f).epsilon(0.02));

		// the motor turns A forwards against B, B gets the opposite torque
		joint->SetMotor(2.0f, 100.0f);
		Simulate(*world, 10);

		CHECK(first->GetAngularVelocity().y - second->GetAngularVelocity().y == doctest::Approx(2.0f).epsilon(0.01));
		CHECK(first->GetAngularVelocity().y == doctest::Approx(1.5f).epsilon(0.02));
	}

	TEST_CASE("Motor of a hinge joint turns any number of times, and is limited by its torque")
	{
		const auto world = CreateWorld();
		const auto ball = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f }, 2.0f);
		const auto joint = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(ball.get(), nullptr, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }));

		// inertia is 2 / 5 * 2 * 0.25 = 0.2, so 1 newton metre gives 5 radians per second squared
		joint->SetMotor(100.0f, 1.0f);
		Simulate(*world, 50);
		CHECK(ball->GetAngularVelocity().z == doctest::Approx(5.0f).epsilon(0.01));

		joint->SetMotor(-6.0f, 1000.0f);

		float turned = 0.0f;
		float previous = joint->GetAngle();

		for (int i = 0; i < 500; i++)
		{
			world->Update(step);

			const float angle = joint->GetAngle();
			CHECK(std::abs(angle) <= XM_PI + 0.0001f);

			turned += std::remainder(angle - previous, XM_2PI);
			previous = angle;
		}

		CHECK(ball->GetAngularVelocity().z == doctest::Approx(-6.0f).epsilon(0.01));
		CHECK(turned == doctest::Approx(-60.0f).epsilon(0.01));

		// stopped drive leaves the speed
		joint->StopDrive();
		Simulate(*world, 20);
		CHECK(ball->GetAngularVelocity().z == doctest::Approx(-6.0f).epsilon(0.01));
	}

	TEST_CASE("Motor of a slider joint reaches its speed and is limited by its force")
	{
		const auto world = CreateWorld();
		const auto box = CreateBody(*world, Box(), { 0.0f, 0.0f, 0.0f }, 2.0f);
		const auto joint = world->CreateSliderJoint(Join<PhysicsSliderJointDescription>(box.get(), nullptr, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }));

		joint->SetMotor(100.0f, 4.0f);
		Simulate(*world, 50);
		CHECK(box->GetLinearVelocity().z == doctest::Approx(2.0f).epsilon(0.01));

		joint->SetMotor(-3.0f, 1000.0f);
		Simulate(*world, 10);

		const float before = joint->GetPosition();
		Simulate(*world, 50);

		CHECK(box->GetLinearVelocity().z == doctest::Approx(-3.0f).epsilon(0.01));
		CHECK(joint->GetPosition() - before == doctest::Approx(-3.0f).epsilon(0.01));
	}

	TEST_CASE("Slow motor keeps the body awake")
	{
		const auto world = CreateWorld();
		const auto ball = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto joint = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(ball.get(), nullptr, { 0.0f, 0.0f, 0.0f }));

		Simulate(*world, 100);
		CHECK(ball->IsSleeping());

		joint->SetMotor(0.02f, 100.0f);
		CHECK_FALSE(ball->IsSleeping());

		Simulate(*world, 500);
		CHECK_FALSE(ball->IsSleeping());
		CHECK(joint->GetAngle() == doctest::Approx(0.2f).epsilon(0.02));

		joint->SetMotor(0.0f, 100.0f);
		Simulate(*world, 100);
		CHECK(ball->IsSleeping());
	}

	TEST_CASE("Limits of hinge and slider joints hold")
	{
		const auto world = CreateWorld();
		const auto ball = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto box = CreateBody(*world, Box(), { 5.0f, 0.0f, 0.0f });

		PhysicsHingeJointDescription hingeDescription = Join<PhysicsHingeJointDescription>(ball.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		hingeDescription.limits = PhysicsJointLimits{ -0.5f, 1.0f };
		const auto hinge = world->CreateHingeJoint(hingeDescription);

		PhysicsSliderJointDescription sliderDescription = Join<PhysicsSliderJointDescription>(box.get(), nullptr, { 5.0f, 0.0f, 0.0f });
		sliderDescription.limits = PhysicsJointLimits{ -0.5f, 1.5f };
		const auto slider = world->CreateSliderJoint(sliderDescription);

		hinge->SetMotor(2.0f, 10.0f);
		slider->SetMotor(2.0f, 10.0f);
		Simulate(*world, 100);

		CHECK(hinge->GetAngle() == doctest::Approx(1.0f).epsilon(0.02));
		CHECK(slider->GetPosition() == doctest::Approx(1.5f).epsilon(0.02));
		CHECK(box->GetPose().position.y == doctest::Approx(1.5f).epsilon(0.02));

		hinge->SetMotor(-2.0f, 10.0f);
		slider->SetMotor(-2.0f, 10.0f);
		Simulate(*world, 100);

		CHECK(hinge->GetAngle() == doctest::Approx(-0.5f).epsilon(0.02));
		CHECK(slider->GetPosition() == doctest::Approx(-0.5f).epsilon(0.02));

		// close to half a turn
		hinge->SetLimits(PhysicsJointLimits{ -3.0f, 3.0f });
		hinge->SetMotor(5.0f, 100.0f);
		Simulate(*world, 150);
		CHECK(hinge->GetAngle() == doctest::Approx(3.0f).epsilon(0.02));

		hinge->SetMotor(-5.0f, 100.0f);
		Simulate(*world, 200);
		CHECK(hinge->GetAngle() == doctest::Approx(-3.0f).epsilon(0.02));

		// equal limits hold at one angle
		hinge->StopDrive();
		hinge->SetLimits(PhysicsJointLimits{ 0.5f, 0.5f });
		slider->StopDrive();
		slider->SetLimits(PhysicsJointLimits{ 1.0f, 1.0f });
		Simulate(*world, 100);
		CHECK(hinge->GetAngle() == doctest::Approx(0.5f).epsilon(0.02));
		CHECK(slider->GetPosition() == doctest::Approx(1.0f).epsilon(0.02));

		// without limits both are free again
		hinge->SetLimits(std::nullopt);
		slider->SetLimits(std::nullopt);
		hinge->SetMotor(1.0f, 100.0f);
		slider->SetMotor(1.0f, 100.0f);
		Simulate(*world, 100);
		CHECK(hinge->GetAngle() == doctest::Approx(2.5f).epsilon(0.02));
		CHECK(slider->GetPosition() == doctest::Approx(3.0f).epsilon(0.02));
	}

	TEST_CASE("Springs settle at their targets")
	{
		const auto world = CreateWorld(true);
		const auto ball = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto box = CreateBody(*world, Box(), { 5.0f, 0.0f, 0.0f }, 2.0f);

		const auto hinge = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(ball.get(), nullptr, { 0.0f, 0.0f, 0.0f }));
		const auto slider = world->CreateSliderJoint(Join<PhysicsSliderJointDescription>(box.get(), nullptr, { 5.0f, 0.0f, 0.0f }));

		hinge->SetSpring(-2.5f, 20.0f, 4.0f, 1000.0f);
		slider->SetSpring(0.5f, 100.0f, 20.0f, 1000.0f);
		Simulate(*world, 250);

		CHECK(hinge->GetAngle() == doctest::Approx(-2.5f).epsilon(0.01));
		// gravity stretches the spring by 2 * 9.81 / 100
		CHECK(slider->GetPosition() == doctest::Approx(0.3038f).epsilon(0.01));

		// too weak to carry the weight of 19.62 newtons
		slider->SetSpring(0.5f, 100.0f, 20.0f, 10.0f);
		Simulate(*world, 50);
		CHECK(slider->GetPosition() < -1.0f);
	}

	TEST_CASE("Limits of a ball joint hold")
	{
		const auto world = CreateWorld();
		const auto swinging = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto twisting = CreateBody(*world, Sphere(), { 5.0f, 0.0f, 0.0f });

		PhysicsBallJointDescription description = Join<PhysicsBallJointDescription>(swinging.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		description.swingLimit = 0.6f;
		const auto swing = world->CreateBallJoint(description);

		description = Join<PhysicsBallJointDescription>(twisting.get(), nullptr, { 5.0f, 0.0f, 0.0f });
		description.twistLimits = PhysicsJointLimits{ -0.3f, 0.8f };
		const auto twist = world->CreateBallJoint(description);

		const auto swingAngle = [&]()
			{
				return std::acos(std::clamp(XMVectorGetY(ToWorld(*swinging, { 0.0f, 1.0f, 0.0f })), -1.0f, 1.0f));
			};

		const auto twistAngle = [&]()
			{
				const PhysicsPose pose = twisting->GetPose();

				return 2.0f * std::atan2(pose.rotation.y, pose.rotation.w);
			};

		swinging->SetAngularVelocity({ 0.0f, 0.0f, 2.0f });
		twisting->SetAngularVelocity({ 0.0f, 2.0f, 0.0f });
		Simulate(*world, 100);

		CHECK(swingAngle() == doctest::Approx(0.6f).epsilon(0.03));
		CHECK(twistAngle() == doctest::Approx(0.8f).epsilon(0.03));

		twisting->SetAngularVelocity({ 0.0f, -2.0f, 0.0f });
		Simulate(*world, 100);
		CHECK(twistAngle() == doctest::Approx(-0.3f).epsilon(0.05));

		swing->SetLimits(1.2f, std::nullopt);
		twist->SetLimits(std::nullopt, std::nullopt);
		swinging->SetAngularVelocity({ 2.0f, 0.0f, 0.0f });
		swinging->SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		twisting->SetAngularVelocity({ 0.0f, -2.0f, 0.0f });
		Simulate(*world, 100);

		CHECK(swingAngle() == doctest::Approx(1.2f).epsilon(0.03));
		CHECK(twistAngle() < -2.0f);
		CHECK(Distance(ToWorld(*swinging, { 0.0f, 0.0f, 0.0f }), XMVectorZero()) < 0.005f);
	}

	TEST_CASE("Distance joint keeps the distance in its range")
	{
		const auto world = CreateWorld();
		const auto first = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Sphere(), { 2.0f, 0.0f, 0.0f });

		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(first.get(), second.get(), { 0.0f, 0.0f, 0.0f });
		description.anchorB = { 2.0f, 0.0f, 0.0f };
		description.minDistance = 1.5f;
		description.maxDistance = 3.0f;
		const auto joint = world->CreateDistanceJoint(description);

		CHECK(joint->GetDistance() == doctest::Approx(2.0f));

		first->SetLinearVelocity({ -1.0f, 0.0f, 0.0f });
		second->SetLinearVelocity({ 1.0f, 0.0f, 0.0f });
		Simulate(*world, 100);
		CHECK(joint->GetDistance() == doctest::Approx(3.0f).epsilon(0.01));

		first->SetLinearVelocity({ 1.0f, 0.0f, 0.0f });
		second->SetLinearVelocity({ -1.0f, 0.0f, 0.0f });
		Simulate(*world, 100);
		CHECK(joint->GetDistance() == doctest::Approx(1.5f).epsilon(0.01));

		joint->SetDistances(4.0f, 5.0f);
		Simulate(*world, 200);
		CHECK(joint->GetDistance() == doctest::Approx(4.0f).epsilon(0.01));
	}

	TEST_CASE("Distance joint as a rope and as a spring")
	{
		const auto world = CreateWorld(true);
		const auto onRope = CreateBody(*world, Sphere(), { 0.0f, -1.0f, 0.0f }, 2.0f);
		const auto onSpring = CreateBody(*world, Sphere(), { 5.0f, -2.0f, 0.0f }, 2.0f);

		// anchorB of the world, anchor of the body
		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(onRope.get(), nullptr, { 0.0f, -1.0f, 0.0f });
		description.anchorB = { 0.0f, 0.0f, 0.0f };
		description.maxDistance = 2.0f;
		const auto rope = world->CreateDistanceJoint(description);

		description = Join<PhysicsDistanceJointDescription>(onSpring.get(), nullptr, { 5.0f, -2.0f, 0.0f });
		description.anchorB = { 5.0f, 0.0f, 0.0f };
		description.minDistance = 2.0f;
		description.maxDistance = 2.0f;
		description.stiffness = 200.0f;
		description.damping = 20.0f;
		const auto spring = world->CreateDistanceJoint(description);

		Simulate(*world, 300);

		CHECK(rope->GetDistance() == doctest::Approx(2.0f).epsilon(0.005));
		// the weight stretches the spring by 2 * 9.81 / 200
		CHECK(spring->GetDistance() == doctest::Approx(2.0981f).epsilon(0.005));
	}

	TEST_CASE("Chain with a heavy ball holds")
	{
		PhysicsWorldOptions options;

		// with 40 times the mass of a link the ball needs this solver
		options.SetSolver(PhysicsSolver::TemporalGaussSeidel);
		const auto world = PhysicsWorld::Create(options);

		// starts to the side, so it swings down
		const ChainStretch stretch = SimulateChain(*world, 20.0f, { 1.0f, 0.0f, 0.0f });
		MESSAGE("swinging chain with 20 kg: stretch " << stretch.total * 100.0f << " %, largest gap " << stretch.largestGap << " m");

		CHECK(stretch.total < 0.06f);
		CHECK(stretch.largestGap < 0.025f);
	}

	TEST_CASE("Chain with a ball holds with the default solver")
	{
		const auto world = CreateWorld(true);

		// hangs still, with 10 times the mass of a link at its end
		const ChainStretch stretch = SimulateChain(*world, 5.0f, { 0.0f, -1.0f, 0.0f });
		MESSAGE("hanging chain with 5 kg: stretch " << stretch.total * 100.0f << " %, largest gap " << stretch.largestGap << " m");

		CHECK(stretch.total < 0.02f);
		CHECK(stretch.largestGap < 0.01f);
	}

	TEST_CASE("Joint breaks by force and calls the handler once")
	{
		const auto world = CreateWorld(true);
		const auto ball = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f }, 2.0f);

		int tag = 0;
		PhysicsFixedJointDescription description = Join<PhysicsFixedJointDescription>(ball.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		description.breakForce = 30.0f;
		description.userData = &tag;
		const auto joint = world->CreateFixedJoint(description);

		std::vector<PhysicsJoint*> broken;
		world->SetJointBreakHandler([&](PhysicsJoint& event) { broken.push_back(&event); });

		// its weight is 19.62 newtons
		Simulate(*world, 100);
		CHECK_FALSE(joint->IsBroken());
		CHECK(broken.empty());

		for (int i = 0; i < 20; i++)
		{
			if (!joint->IsBroken())
				ball->AddForce({ 0.0f, -20.0f, 0.0f });

			world->Update(step);
		}

		REQUIRE(broken.size() == 1);
		CHECK(broken.front() == joint.get());
		CHECK(broken.front()->GetUserData() == &tag);
		CHECK(joint->IsBroken());
		CHECK(joint->IsAttached());

		Simulate(*world, 50);
		CHECK(ball->GetPose().position.y < -3.0f);
		CHECK(broken.size() == 1);
	}

	TEST_CASE("Joint breaks by torque, also without a handler")
	{
		const auto world = CreateWorld(true);

		// 1 kg at 1 metre needs 9.81 newton metres
		const auto held = CreateBody(*world, Sphere(0.1f), { 1.0f, 0.0f, 0.0f });
		const auto dropped = CreateBody(*world, Sphere(0.1f), { 1.0f, 0.0f, 5.0f });

		PhysicsFixedJointDescription description = Join<PhysicsFixedJointDescription>(held.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		description.breakTorque = 12.0f;
		const auto strong = world->CreateFixedJoint(description);

		description = Join<PhysicsFixedJointDescription>(dropped.get(), nullptr, { 0.0f, 0.0f, 5.0f });
		description.breakTorque = 8.0f;
		const auto weak = world->CreateFixedJoint(description);

		Simulate(*world, 50);

		CHECK_FALSE(strong->IsBroken());
		CHECK(weak->IsBroken());
		CHECK(held->GetPose().position.y == doctest::Approx(0.0f).epsilon(0.02));
		CHECK(dropped->GetPose().position.y < -3.0f);
	}

	TEST_CASE("Break handler may destroy and create")
	{
		const auto world = CreateWorld(true);

		std::array<std::unique_ptr<PhysicsBody>, 3> balls;
		std::array<std::unique_ptr<PhysicsFixedJoint>, 3> joints;
		std::unique_ptr<PhysicsHingeJoint> replacement;

		for (std::size_t i = 0; i < 3; i++)
		{
			balls[i] = CreateBody(*world, Sphere(), { static_cast<float>(i) * 3.0f, 0.0f, 0.0f }, 2.0f);

			PhysicsFixedJointDescription description = Join<PhysicsFixedJointDescription>(balls[i].get(), nullptr, { 0.0f, 0.0f, 0.0f });
			description.breakForce = 10.0f;
			joints[i] = world->CreateFixedJoint(description);
		}

		int count = 0;

		world->SetJointBreakHandler([&](PhysicsJoint& event)
			{
				count++;
				CHECK(&event == joints[0].get());

				// the second one is destroyed and the third one detached before their events
				joints[0].reset();
				joints[1].reset();
				balls[2].reset();
				CHECK_FALSE(joints[2]->IsAttached());

				replacement = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(balls[0].get(), nullptr, { 0.0f, 0.0f, 0.0f }));
			});

		Simulate(*world, 10);

		CHECK(count == 1);
		REQUIRE(replacement != nullptr);
		CHECK(replacement->IsAttached());
		CHECK_THROWS(joints[2]->IsBroken());
	}

	TEST_CASE("Break handler which throws keeps the other events")
	{
		const auto world = CreateWorld(true);
		const auto first = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f }, 2.0f);
		const auto second = CreateBody(*world, Sphere(), { 3.0f, 0.0f, 0.0f }, 2.0f);

		PhysicsFixedJointDescription description = Join<PhysicsFixedJointDescription>(first.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		description.breakForce = 10.0f;
		const auto firstJoint = world->CreateFixedJoint(description);

		description.bodyA = second.get();
		const auto secondJoint = world->CreateFixedJoint(description);

		std::vector<PhysicsJoint*> broken;
		world->SetJointBreakHandler([&](PhysicsJoint& joint)
			{
				broken.push_back(&joint);

				if (broken.size() == 1)
					throw std::runtime_error("handler");
			});

		CHECK_THROWS_AS(Simulate(*world, 5), std::runtime_error);
		Simulate(*world, 5);

		REQUIRE(broken.size() == 2);
		CHECK(broken[0] == firstJoint.get());
		CHECK(broken[1] == secondJoint.get());
	}

	TEST_CASE("Joined bodies collide only when asked to")
	{
		const auto world = CreateWorld();
		const auto first = CreateBody(*world, Box(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Box(), { 0.5f, 0.0f, 0.0f });
		const auto third = CreateBody(*world, Box(), { 0.0f, 10.0f, 0.0f });
		const auto fourth = CreateBody(*world, Box(), { 0.5f, 10.0f, 0.0f });

		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(first.get(), second.get(), { 0.0f, 0.0f, 0.0f });
		description.anchorB = { 0.5f, 0.0f, 0.0f };
		const auto without = world->CreateDistanceJoint(description);

		description.bodyA = third.get();
		description.bodyB = fourth.get();
		description.anchor = { 0.0f, 10.0f, 0.0f };
		description.anchorB = { 0.5f, 10.0f, 0.0f };
		description.bodiesCollide = true;
		const auto with = world->CreateDistanceJoint(description);

		Simulate(*world, 100);

		CHECK(without->GetDistance() == doctest::Approx(0.5f));
		CHECK(with->GetDistance() > 0.99f);
	}

	TEST_CASE("Bodies of a destroyed or broken joint collide again")
	{
		const auto world = CreateWorld();

		std::array<std::unique_ptr<PhysicsBody>, 4> boxes;

		for (std::size_t i = 0; i < 4; i++)
			boxes[i] = CreateBody(*world, Box(), { static_cast<float>(i % 2) * 0.5f, static_cast<float>(i / 2) * 10.0f, 0.0f });

		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(boxes[0].get(), boxes[1].get(), { 0.0f, 0.0f, 0.0f });
		description.anchorB = { 0.5f, 0.0f, 0.0f };
		auto destroyed = world->CreateDistanceJoint(description);

		PhysicsFixedJointDescription fixed = Join<PhysicsFixedJointDescription>(boxes[2].get(), boxes[3].get(), { 0.25f, 10.0f, 0.0f });
		fixed.breakForce = 1.0f;
		const auto broken = world->CreateFixedJoint(fixed);

		Simulate(*world, 100);
		CHECK(boxes[0]->IsSleeping());
		CHECK_FALSE(broken->IsBroken());

		destroyed.reset();
		CHECK_FALSE(boxes[0]->IsSleeping());
		CHECK_FALSE(boxes[1]->IsSleeping());

		boxes[2]->AddImpulse({ -0.2f, 0.0f, 0.0f });
		Simulate(*world, 100);

		CHECK(broken->IsBroken());
		CHECK(boxes[1]->GetPose().position.x - boxes[0]->GetPose().position.x > 0.99f);
		CHECK(boxes[3]->GetPose().position.x - boxes[2]->GetPose().position.x > 0.99f);
	}

	TEST_CASE("Contact events end when a joint stops the collision, and begin again without it")
	{
		const auto world = CreateWorld();

		PhysicsBodyDescription body;
		body.shape = Box();
		body.reportsContacts = true;
		const auto first = world->CreateBody(body);
		body.position = { 0.9f, 0.0f, 0.0f };
		body.motionType = PhysicsMotionType::Kinematic;
		const auto second = world->CreateBody(body);

		int begun = 0;
		int ended = 0;
		world->SetContactHandler([&](const PhysicsContactEvent& event) { (event.hasBegun ? begun : ended)++; });

		world->Update(step);
		CHECK(begun == 1);

		first->SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		first->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
		auto joint = world->CreateFixedJoint(Join<PhysicsFixedJointDescription>(first.get(), second.get(), { 0.45f, 0.0f, 0.0f }));

		Simulate(*world, 5);
		MESSAGE("after joining: " << begun << " begun, " << ended << " ended");
		CHECK(ended == 1);

		joint.reset();
		first->SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		Simulate(*world, 5);
		MESSAGE("after destroying: " << begun << " begun, " << ended << " ended");
		CHECK(begun == 2);
	}

	TEST_CASE("Bodies don't collide while one of their joints forbids it")
	{
		const auto world = CreateWorld();
		const auto first = CreateBody(*world, Box(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Box(), { 0.5f, 0.0f, 0.0f });

		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(first.get(), second.get(), { 0.0f, 0.0f, 0.0f });
		description.anchorB = { 0.5f, 0.0f, 0.0f };
		const auto forbids = world->CreateDistanceJoint(description);

		description.bodiesCollide = true;
		auto allows = world->CreateDistanceJoint(description);

		Simulate(*world, 20);
		CHECK(forbids->GetDistance() == doctest::Approx(0.5f));

		allows.reset();
		Simulate(*world, 50);
		CHECK(forbids->GetDistance() == doctest::Approx(0.5f));
	}

	TEST_CASE("Joining bodies which already collide stops that")
	{
		const auto world = CreateWorld();
		const auto first = CreateBody(*world, Box(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Box(), { 0.9f, 0.0f, 0.0f });

		Simulate(*world, 1);
		first->SetPose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		second->SetPose({ 0.5f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
		first->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
		second->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });

		PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(first.get(), second.get(), { 0.0f, 0.0f, 0.0f });
		description.anchorB = { 0.5f, 0.0f, 0.0f };
		const auto joint = world->CreateDistanceJoint(description);

		Simulate(*world, 50);
		CHECK(joint->GetDistance() == doctest::Approx(0.5f));
	}

	TEST_CASE("Joint follows a moving kinematic body")
	{
		const auto world = CreateWorld();
		const auto carrier = CreateBody(*world, Box(), { 0.0f, 0.0f, 0.0f }, 1.0f, PhysicsMotionType::Kinematic);
		const auto box = CreateBody(*world, Box(), { 2.0f, 0.0f, 0.0f });
		const auto joint = world->CreateFixedJoint(Join<PhysicsFixedJointDescription>(box.get(), carrier.get(), { 1.0f, 0.0f, 0.0f }));

		Simulate(*world, 100);
		CHECK(box->IsSleeping());

		for (int i = 1; i <= 100; i++)
		{
			carrier->SetKinematicTarget({ 0.0f, static_cast<float>(i) * 0.02f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
			world->Update(step);
		}

		Simulate(*world, 5);

		CHECK(box->GetPose().position.x == doctest::Approx(2.0f).epsilon(0.01));
		CHECK(box->GetPose().position.y == doctest::Approx(2.0f).epsilon(0.01));
	}

	TEST_CASE("Joints, bodies and worlds can be destroyed in any order")
	{
		// 0: A, 1: B, 2: world, 3: joint
		std::array<int, 4> order = { 0, 1, 2, 3 };

		do
		{
			auto world = CreateWorld();
			auto bodyA = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
			auto bodyB = CreateBody(*world, Sphere(), { 2.0f, 0.0f, 0.0f });
			auto joint = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(bodyA.get(), bodyB.get(), { 1.0f, 0.0f, 0.0f }));
			joint->SetMotor(1.0f, 1.0f);
			world->Update(step);

			bool isAttached = true;

			for (const int destroyed : order)
			{
				switch (destroyed)
				{
					case 0: bodyA.reset(); break;
					case 1: bodyB.reset(); break;
					case 2: world.reset(); break;
					case 3: joint.reset(); break;
				}

				if (joint == nullptr)
					continue;

				isAttached = isAttached && destroyed == 3;
				CHECK(joint->IsAttached() == isAttached);

				if (!isAttached)
				{
					CHECK_THROWS(joint->GetType());
					CHECK_THROWS(joint->GetBodyA());
					CHECK_THROWS(joint->GetUserData());
					CHECK_THROWS(joint->IsBroken());
					CHECK_THROWS(joint->GetAngle());
					CHECK_THROWS(joint->SetMotor(1.0f, 1.0f));
					CHECK_THROWS(joint->SetLimits(std::nullopt));
					CHECK_THROWS(joint->StopDrive());
				}

				if (world != nullptr)
					world->Update(step);
			}
		} while (std::next_permutation(order.begin(), order.end()));
	}

	TEST_CASE("Event handlers can destroy and create joined bodies")
	{
		const auto world = CreateWorld();

		PhysicsBodyDescription body;
		body.shape = Box();
		body.reportsContacts = true;
		auto first = world->CreateBody(body);
		body.position = { 0.9f, 0.0f, 0.0f };
		const auto touching = world->CreateBody(body);

		const auto other = CreateBody(*world, Sphere(), { 0.0f, 3.0f, 0.0f });
		auto joint = world->CreateBallJoint(Join<PhysicsBallJointDescription>(first.get(), other.get(), { 0.0f, 1.5f, 0.0f }));

		std::unique_ptr<PhysicsDistanceJoint> created;

		world->SetContactHandler([&](const PhysicsContactEvent&)
			{
				if (first == nullptr)
					return;

				first.reset();
				CHECK_FALSE(joint->IsAttached());
				joint.reset();

				PhysicsDistanceJointDescription description = Join<PhysicsDistanceJointDescription>(touching.get(), other.get(), { 0.9f, 0.0f, 0.0f });
				description.anchorB = { 0.0f, 3.0f, 0.0f };
				created = world->CreateDistanceJoint(description);
			});

		Simulate(*world, 5);

		REQUIRE(created != nullptr);
		CHECK(created->IsAttached());
	}

	TEST_CASE("Invalid joints throw")
	{
		const auto world = CreateWorld();
		const auto otherWorld = CreateWorld();

		const auto body = CreateBody(*world, Sphere(), { 0.0f, 0.0f, 0.0f });
		const auto second = CreateBody(*world, Sphere(), { 2.0f, 0.0f, 0.0f });
		const auto fixed = CreateBody(*world, Sphere(), { 4.0f, 0.0f, 0.0f }, 1.0f, PhysicsMotionType::Static);
		const auto kinematic = CreateBody(*world, Sphere(), { 6.0f, 0.0f, 0.0f }, 1.0f, PhysicsMotionType::Kinematic);
		const auto foreign = CreateBody(*otherWorld, Sphere(), { 0.0f, 0.0f, 0.0f });

		const auto throws = [&](PhysicsBody* bodyA, PhysicsBody* bodyB, const auto& change)
			{
				PhysicsHingeJointDescription description = Join<PhysicsHingeJointDescription>(bodyA, bodyB, { 0.0f, 0.0f, 0.0f });
				change(description);

				CHECK_THROWS(world->CreateHingeJoint(description));
			};

		const auto nothing = [](PhysicsHingeJointDescription&) {};
		const float infinity = std::numeric_limits<float>::infinity();

		throws(nullptr, body.get(), nothing);
		throws(body.get(), body.get(), nothing);
		throws(fixed.get(), body.get(), nothing);
		throws(kinematic.get(), nullptr, nothing);
		throws(kinematic.get(), fixed.get(), nothing);
		throws(foreign.get(), nullptr, nothing);
		throws(body.get(), foreign.get(), nothing);
		throws(body.get(), nullptr, [](auto& description) { description.axis = { 0.0f, 0.0f, 0.0f }; });
		throws(body.get(), nullptr, [&](auto& description) { description.axis = { infinity, 0.0f, 0.0f }; });
		throws(body.get(), nullptr, [&](auto& description) { description.anchor = { 0.0f, infinity, 0.0f }; });
		throws(body.get(), nullptr, [](auto& description) { description.breakForce = 0.0f; });
		throws(body.get(), nullptr, [](auto& description) { description.breakTorque = std::nanf(""); });
		throws(body.get(), nullptr, [](auto& description) { description.limits = PhysicsJointLimits{ 1.0f, -1.0f }; });
		throws(body.get(), nullptr, [](auto& description) { description.limits = PhysicsJointLimits{ -4.0f, 1.0f }; });
		throws(body.get(), nullptr, [&](auto& description) { description.limits = PhysicsJointLimits{ 0.0f, infinity }; });

		PhysicsBallJointDescription ball = Join<PhysicsBallJointDescription>(body.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		ball.swingLimit = 0.0f;
		CHECK_THROWS(world->CreateBallJoint(ball));
		ball.swingLimit = XM_PI;
		CHECK_THROWS(world->CreateBallJoint(ball));

		PhysicsDistanceJointDescription distance = Join<PhysicsDistanceJointDescription>(body.get(), nullptr, { 0.0f, 0.0f, 0.0f });
		distance.minDistance = 2.0f;
		distance.maxDistance = 1.0f;
		CHECK_THROWS(world->CreateDistanceJoint(distance));
		distance.minDistance = -1.0f;
		CHECK_THROWS(world->CreateDistanceJoint(distance));
		distance.minDistance = 0.0f;
		distance.stiffness = -1.0f;
		CHECK_THROWS(world->CreateDistanceJoint(distance));

		const auto hinge = world->CreateHingeJoint(Join<PhysicsHingeJointDescription>(body.get(), fixed.get(), { 0.0f, 0.0f, 0.0f }));
		const auto slider = world->CreateSliderJoint(Join<PhysicsSliderJointDescription>(second.get(), kinematic.get(), { 2.0f, 0.0f, 0.0f }));

		CHECK_THROWS(hinge->SetMotor(infinity, 1.0f));
		CHECK_THROWS(hinge->SetMotor(1.0f, -1.0f));
		CHECK_THROWS(hinge->SetMotor(1.0f, infinity));
		CHECK_THROWS(hinge->SetSpring(XM_PI, 1.0f, 1.0f, 1.0f));
		CHECK_THROWS(hinge->SetSpring(0.0f, -1.0f, 1.0f, 1.0f));
		CHECK_THROWS(hinge->SetLimits(PhysicsJointLimits{ 1.0f, 0.0f }));
		CHECK_THROWS(slider->SetSpring(infinity, 1.0f, 1.0f, 1.0f));
		CHECK_THROWS(slider->SetLimits(PhysicsJointLimits{ 1.0f, 0.0f }));

		world->Update(step);
	}
}
