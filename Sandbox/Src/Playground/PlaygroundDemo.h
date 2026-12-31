#pragma once
#include "Includes/CppIncludes.h"
#include "PlayerCharacter.h"
#include "Vehicle.h"

class PlaygroundCourse;

// what the demo wants in one step, the same as what the input of a user gives
struct PlaygroundDemoControls
{
	CharacterInput character;
	VehicleInput vehicle;
	std::optional<float> cameraYaw;
	bool enterOrLeaveVehicle = false;
};

// "-playground -demo": a run through the playground without a user, which checks what it sees
class PlaygroundDemo
{
public:
	PlaygroundDemo(const PlaygroundCourse& course, const PlayerCharacter& character, const Vehicle& vehicle);

public:
	// before every physics step
	PlaygroundDemoControls FixedUpdate(float deltaTime);

	std::string GetSummary() const;

private:
	struct Step
	{
		// true when done, called with the time since the step began
		std::function<bool(float, PlaygroundDemoControls&)> run;
	};

	struct Check
	{
		std::string name;
		bool passed = false;
	};

private:
	void Walk(float x, float z, bool run = false);
	void Until(float timeout, std::function<bool(float, PlaygroundDemoControls&)> condition);
	void Wait(float seconds, std::optional<float> cameraYaw = {});
	void Expect(std::string name, std::function<bool()> condition);
	void Do(std::function<void()> action);

private:
	const PlaygroundCourse& m_course;
	const PlayerCharacter& m_character;
	const Vehicle& m_vehicle;

	std::vector<Step> m_steps;
	std::vector<Check> m_checks;
	size_t m_checkCount = 0;
	size_t m_step = 0;
	float m_stepTime = 0.0f;
	float m_time = 0.0f;

	bool m_leftGround = false;
	bool m_timedOut = false;
	float m_vehicleStartZ = 0.0f;
};
