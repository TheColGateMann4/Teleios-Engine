#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

struct VehicleInput
{
	float throttle = 0.0f; // -1..1, against the direction of travel it brakes
	float steer = 0.0f; // -1..1, positive to the right
	bool brake = false;
};

// car on four rays: a dynamic box, held up and driven by forces at the wheels. Update it before every physics step
class Vehicle
{
public:
	static constexpr unsigned int wheelCount = 4; // front left, front right, rear left, rear right
	static constexpr DirectX::XMFLOAT3 halfExtents = { 1.0f, 0.3f, 2.0f };
	static constexpr float mass = 1200.0f;
	static constexpr float wheelRadius = 0.4f;
	static constexpr float suspensionLength = 0.35f; // without load
	static constexpr float maxSpeed = 15.0f;

public:
	Vehicle(PhysicsWorld& world, const DirectX::XMFLOAT3& position, float yaw);

public:
	void FixedUpdate(float deltaTime, const VehicleInput& input);

	// where the engine stops pushing forwards, maxSpeed without a call
	void SetSpeedLimit(float speed);

	// stands upright and still there
	void Teleport(const DirectX::XMFLOAT3& position, float yaw);

	// before every physics step, for drawing between steps
	void StorePose();

public:
	PhysicsBody& GetBody() const;
	PhysicsPose GetInterpolatedPose(float alpha) const;

	// relative to the chassis
	PhysicsPose GetWheelPose(unsigned int wheel) const;

	bool IsWheelOnGround(unsigned int wheel) const;
	float GetForwardSpeed() const;

private:
	struct Wheel
	{
		DirectX::XMFLOAT3 attachment = { 0.0f, 0.0f, 0.0f }; // top of the suspension, local
		float length = suspensionLength;
		float steerAngle = 0.0f;
		float spin = 0.0f;
		bool isOnGround = false;
	};

private:
	PhysicsWorld& m_world;
	std::unique_ptr<PhysicsBody> m_body;
	std::array<Wheel, wheelCount> m_wheels = {};
	PhysicsPose m_previousPose;
	float m_speedLimit = maxSpeed;
};
