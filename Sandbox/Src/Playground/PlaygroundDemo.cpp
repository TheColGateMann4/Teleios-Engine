#include "PlaygroundDemo.h"
#include "PlaygroundCourse.h"

#include "Physics/PhysicsBody.h"

PlaygroundDemo::PlaygroundDemo(const PlaygroundCourse& course, const PlayerCharacter& character, const Vehicle& vehicle)
	:
	m_course(course),
	m_character(character),
	m_vehicle(vehicle)
{
	const auto isAtHeight = [this](float height) { return m_character.IsOnGround() && std::abs(m_character.GetFeetHeight() - height) < 0.15f; };

	// stairs of 25 cm
	Wait(1.0f, 0.0f);
	Walk(7.0f, 3.5f);
	Walk(7.0f, 8.0f);
	Expect("climbed the stairs", [isAtHeight]() { return isAtHeight(1.25f); });
	Wait(0.5f);
	Do([this]() { m_leftGround = false; });
	Walk(7.0f, 3.5f);
	Expect("stayed on the ground down the stairs", [this]() { return !m_leftGround && m_character.GetFeetHeight() < 0.1f; });

	// slope of 35 degrees
	Walk(-10.0f, 3.5f, true);
	Walk(-10.0f, 10.5f);
	Expect("walked up the slope", [isAtHeight]() { return isAtHeight(PlaygroundCourse::rampLength * std::sin(DirectX::XMConvertToRadians(35.0f))); });
	Do([this]() { m_leftGround = false; });
	Walk(-10.0f, 3.5f);
	Expect("stayed on the ground down the slope", [this]() { return !m_leftGround && m_character.GetFeetHeight() < 0.1f; });

	// door into the room
	Walk(-12.0f, -3.0f, true);
	Walk(-12.0f, -5.0f);
	Until(4.0f, [this](float, PlaygroundDemoControls&) { return m_course.GetDoorAngle() > 1.4f; });
	Expect("door opened", [this]() { return m_course.GetDoorAngle() > 1.4f; });
	// looked at from the side, where the open door can be seen
	Wait(2.0f, DirectX::XM_PI - 0.7f);
	Walk(-12.0f, -9.0f);
	Expect("walked through the door", [this]() { return m_character.GetPosition().z < -8.5f; });
	Walk(-12.0f, -3.0f);
	Wait(3.0f);
	Expect("door closed", [this]() { return std::abs(m_course.GetDoorAngle()) < 0.1f; });

	// chain
	Walk(-8.0f, -4.5f, true);
	Walk(6.0f, -3.5f, true);
	Wait(3.0f, DirectX::XM_PI);
	Expect("chain holds", [this]() { return m_course.GetBallDistance() < m_course.GetChainLength() + 0.15f; });

	// lift, entered while it waits at the bottom
	Walk(11.0f, -4.5f);
	Walk(14.0f, -4.5f);
	Until(20.0f, [this](float, PlaygroundDemoControls& controls)
		{
			controls.cameraYaw = DirectX::XM_PI;

			return m_course.GetLiftWaitAtBottom() > 2.0f;
		});
	Walk(14.0f, -8.0f);
	Until(12.0f, [this](float, PlaygroundDemoControls& controls)
		{
			controls.cameraYaw = DirectX::XM_PIDIV2;

			return m_course.GetLiftHeight() >= PlaygroundCourse::liftTravel - 0.001f;
		});
	Expect("rode the lift", [isAtHeight]() { return isAtHeight(PlaygroundCourse::liftTravel + 0.1f); });
	Walk(16.5f, -8.0f);
	Expect("stepped onto the landing", [this, isAtHeight]() { return isAtHeight(PlaygroundCourse::liftTravel + 0.1f) && m_character.GetPosition().x > 15.8f; });

	// vehicle
	Walk(16.5f, -4.5f);
	Walk(19.8f, -4.0f);
	Wait(0.5f, 0.0f);
	Until(0.1f, [](float, PlaygroundDemoControls& controls)
		{
			controls.enterOrLeaveVehicle = true;

			return true;
		});
	Do([this]() { m_vehicleStartZ = m_vehicle.GetBody().GetPose().position.z; });
	Until(1.6f, [](float, PlaygroundDemoControls& controls)
		{
			controls.vehicle.throttle = 1.0f;

			return false;
		});
	Expect("vehicle drove", [this]() { return m_vehicle.GetBody().GetPose().position.z - m_vehicleStartZ > 5.0f; });
	Until(1.3f, [](float, PlaygroundDemoControls& controls)
		{
			controls.vehicle.throttle = 0.4f;
			controls.vehicle.steer = 0.8f;

			return false;
		});
	Until(5.0f, [this](float, PlaygroundDemoControls& controls)
		{
			controls.vehicle.brake = true;

			return std::abs(m_vehicle.GetForwardSpeed()) < 0.1f;
		});
	Expect("vehicle turned right and stopped upright", [this]()
		{
			const PhysicsPose pose = m_vehicle.GetBody().GetPose();
			const DirectX::XMVECTOR rotation = DirectX::XMLoadFloat4(&pose.rotation);
			const DirectX::XMVECTOR forward = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), rotation);
			const DirectX::XMVECTOR up = DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), rotation);

			return DirectX::XMVectorGetX(forward) > 0.2f && DirectX::XMVectorGetY(up) > 0.95f && std::abs(m_vehicle.GetForwardSpeed()) < 0.3f;
		});
}

PlaygroundDemoControls PlaygroundDemo::FixedUpdate(float deltaTime)
{
	PlaygroundDemoControls controls;

	m_time += deltaTime;

	if (!m_character.IsOnGround() && m_character.IsActive())
		m_leftGround = true;

	if (m_step >= m_steps.size())
	{
		// a parked car stays where it is
		return controls;
	}

	m_stepTime += deltaTime;

	if (m_steps[m_step].run(m_stepTime, controls))
	{
		m_step++;
		m_stepTime = 0.0f;

		if (m_step == m_steps.size())
		{
			std::printf("demo: finished after %.1f s, %s\n", m_time, GetSummary().c_str());
			std::fflush(stdout);
		}
	}

	return controls;
}

std::string PlaygroundDemo::GetSummary() const
{
	size_t passed = 0;
	std::string failed;

	for (const Check& check : m_checks)
		if (check.passed)
			passed++;
		else
			failed += (failed.empty() ? "" : "; ") + check.name;

	std::string summary = "demo " + std::to_string(passed) + "/" + std::to_string(m_checkCount) + " checks passed";

	if (m_checks.size() < m_checkCount)
		summary += " (" + std::to_string(m_checkCount - m_checks.size()) + " not reached)";

	if (!failed.empty())
		summary += " (failed: " + failed + ")";

	return summary;
}

void PlaygroundDemo::Walk(float x, float z, bool run)
{
	Until(12.0f, [this, x, z, run](float, PlaygroundDemoControls& controls)
		{
			const DirectX::XMFLOAT3 position = m_character.GetPosition();
			const DirectX::XMFLOAT2 way = { x - position.x, z - position.z };
			const float distance = std::sqrt(way.x * way.x + way.y * way.y);

			if (distance < 0.25f)
				return true;

			// slower for the last bit, so that it doesn't run past
			const float part = std::min(distance / 0.6f, 1.0f) / distance;

			controls.character.move = { way.x * part, way.y * part };
			controls.character.run = run && distance > 2.0f;
			controls.cameraYaw = std::atan2(way.x, way.y);

			return false;
		});
}

void PlaygroundDemo::Until(float timeout, std::function<bool(float, PlaygroundDemoControls&)> condition)
{
	m_steps.push_back({ [timeout, condition = std::move(condition)](float time, PlaygroundDemoControls& controls)
		{
			return condition(time, controls) || time >= timeout;
		} });
}

void PlaygroundDemo::Wait(float seconds, std::optional<float> cameraYaw)
{
	Until(seconds, [cameraYaw](float, PlaygroundDemoControls& controls)
		{
			controls.cameraYaw = cameraYaw;

			return false;
		});
}

void PlaygroundDemo::Expect(std::string name, std::function<bool()> condition)
{
	m_checkCount++;

	m_steps.push_back({ [this, name = std::move(name), condition = std::move(condition)](float, PlaygroundDemoControls&)
		{
			const bool passed = condition();

			m_checks.push_back({ name, passed });

			const bool isDriving = !m_character.IsActive();
			const DirectX::XMFLOAT3 position = isDriving ? m_vehicle.GetBody().GetPose().position : m_character.GetPosition();

			std::printf("demo: %6.1f s  %s  %s (%s at %.2f %.2f %.2f)\n", m_time, passed ? "PASS" : "FAIL", name.c_str(), isDriving ? "vehicle" : "character", position.x, position.y, position.z);
			std::fflush(stdout);

			return true;
		} });
}

void PlaygroundDemo::Do(std::function<void()> action)
{
	m_steps.push_back({ [action = std::move(action)](float, PlaygroundDemoControls&)
		{
			action();

			return true;
		} });
}
