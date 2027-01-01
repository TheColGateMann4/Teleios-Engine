#include "Vehicle.h"
#include "PlaygroundLayers.h"

#include "Physics/PhysicsShape.h"

namespace
{
	using namespace DirectX;

	constexpr float gravity = 9.81f;
	constexpr float springStiffness = 30000.0f; // newtons per metre, of one wheel
	constexpr float springDamping = 4500.0f;
	constexpr float engineForce = 8000.0f; // of all wheels
	constexpr float reverseSpeed = 6.0f;
	constexpr float brakeForce = 14000.0f;
	constexpr float tireFriction = 1.2f;
	constexpr float gripRate = 15.0f; // part of the sideways speed which a tire removes in a second
	constexpr float maxSteerAngle = 0.55f;
	constexpr float forceHeight = 0.35f; // tire forces act this far above the ground, which reduces the roll

	float Dot(XMVECTOR a, XMVECTOR b)
	{
		return XMVectorGetX(XMVector3Dot(a, b));
	}

	XMFLOAT3 Store(XMVECTOR value)
	{
		XMFLOAT3 result;
		XMStoreFloat3(&result, value);

		return result;
	}

	XMFLOAT4 GetYawRotation(float yaw)
	{
		XMFLOAT4 result;
		XMStoreFloat4(&result, XMQuaternionRotationRollPitchYaw(0.0f, yaw, 0.0f));

		return result;
	}
}

Vehicle::Vehicle(PhysicsWorld& world, const DirectX::XMFLOAT3& position, float yaw)
	:
	m_world(world)
{
	PhysicsBodyDescription description;
	description.shape = std::make_shared<PhysicsBoxShape>(halfExtents);
	description.position = position;
	description.rotation = GetYawRotation(yaw);
	description.mass = mass;
	description.centerOfMass = XMFLOAT3{ 0.0f, -0.35f, 0.0f };
	description.angularDamping = 0.3f;
	description.friction = 0.4f;
	description.layer = PlaygroundLayers::loose;
	description.reportsContacts = true;
	description.userData = this;

	m_body = m_world.CreateBody(description);
	m_previousPose = m_body->GetPose();

	m_wheels[0].attachment = { -1.0f, -0.2f, 1.45f };
	m_wheels[1].attachment = { 1.0f, -0.2f, 1.45f };
	m_wheels[2].attachment = { -1.0f, -0.2f, -1.45f };
	m_wheels[3].attachment = { 1.0f, -0.2f, -1.45f };
}

void Vehicle::FixedUpdate(float deltaTime, const VehicleInput& input)
{
	const PhysicsPose pose = m_body->GetPose();
	const XMVECTOR rotation = XMLoadFloat4(&pose.rotation);
	const XMVECTOR position = XMLoadFloat3(&pose.position);
	const XMVECTOR up = XMVector3Rotate(XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), rotation);
	const XMFLOAT3 down = Store(XMVectorNegate(up));

	const float speed = GetForwardSpeed();
	const float throttle = std::clamp(input.throttle, -1.0f, 1.0f);
	const bool isBraking = input.brake || (throttle * speed < 0.0f && std::abs(speed) > 0.5f);
	const bool isParked = !isBraking && std::abs(throttle) < 0.05f && std::abs(speed) < 1.0f;

	// less lock at speed, so that a turn doesn't tip the car over
	const float steerAngle = std::clamp(input.steer, -1.0f, 1.0f) * maxSteerAngle / (1.0f + (speed * speed) / 64.0f);

	PhysicsQueryFilter filter;
	filter.layerMask = (1u << PlaygroundLayers::scenery) | (1u << PlaygroundLayers::loose);
	filter.ignoredBody = m_body.get();

	struct Contact
	{
		std::optional<PhysicsRaycastHit> hit;
		XMVECTOR origin = {};
	};

	std::array<Contact, wheelCount> contacts = {};
	unsigned int groundedCount = 0;

	for (unsigned int i = 0; i < wheelCount; i++)
	{
		contacts[i].origin = XMVectorAdd(position, XMVector3Rotate(XMLoadFloat3(&m_wheels[i].attachment), rotation));
		contacts[i].hit = m_world.Raycast(Store(contacts[i].origin), down, suspensionLength + wheelRadius, filter);

		if (contacts[i].hit)
			groundedCount++;
	}

	for (unsigned int i = 0; i < wheelCount; i++)
	{
		Wheel& wheel = m_wheels[i];
		const std::optional<PhysicsRaycastHit>& hit = contacts[i].hit;

		wheel.steerAngle = i < 2 ? steerAngle : 0.0f;
		wheel.isOnGround = hit.has_value();
		wheel.length = hit ? std::max(hit->distance - wheelRadius, 0.0f) : suspensionLength;
		wheel.spin = std::remainder(wheel.spin + speed * deltaTime / wheelRadius, XM_2PI);

		if (!hit)
			continue;

		const XMVECTOR origin = contacts[i].origin;
		const XMVECTOR normal = XMLoadFloat3(&hit->normal);
		const XMFLOAT3 groundVelocityValue = hit->body->GetVelocityAtPosition(hit->point);
		const XMVECTOR groundVelocity = XMLoadFloat3(&groundVelocityValue);
		const XMFLOAT3 originVelocityValue = m_body->GetVelocityAtPosition(Store(origin));

		// spring and damper
		const float compression = suspensionLength + wheelRadius - hit->distance;
		const float closingSpeed = -Dot(XMVectorSubtract(XMLoadFloat3(&originVelocityValue), groundVelocity), up);
		const float load = std::max(springStiffness * compression + springDamping * closingSpeed, 0.0f);

		m_body->AddForceAtPosition(Store(XMVectorScale(up, load)), Store(origin));

		// tire, in the plane of the ground
		XMVECTOR forward = XMVector3Rotate(XMVectorSet(std::sin(wheel.steerAngle), 0.0f, std::cos(wheel.steerAngle), 0.0f), rotation);
		forward = XMVector3Normalize(XMVectorSubtract(forward, XMVectorScale(normal, Dot(forward, normal))));
		const XMVECTOR side = XMVector3Cross(normal, forward);

		const XMVECTOR point = XMLoadFloat3(&hit->point);
		const XMFLOAT3 velocityValue = m_body->GetVelocityAtPosition(hit->point);
		const XMVECTOR velocity = XMVectorSubtract(XMLoadFloat3(&velocityValue), groundVelocity);

		const float massShare = mass / float(groundedCount);
		const XMVECTOR gravityForce = XMVectorSet(0.0f, -gravity * massShare, 0.0f, 0.0f);
		const float alongSpeed = Dot(velocity, forward);

		// the part of the weight which pulls down a slope is held directly, or the car would creep
		float sideForce = -Dot(velocity, side) * massShare * gripRate - Dot(gravityForce, side);
		float alongForce = 0.0f;

		if (isBraking)
			alongForce = std::clamp(-alongSpeed * massShare * 20.0f - Dot(gravityForce, forward), -brakeForce / wheelCount, brakeForce / wheelCount);
		else if (isParked)
			alongForce = -alongSpeed * massShare * 10.0f - Dot(gravityForce, forward);
		else if (std::abs(throttle) >= 0.05f)
		{
			const float limit = throttle > 0.0f ? m_speedLimit : reverseSpeed;
			const float towards = throttle > 0.0f ? speed : -speed;

			alongForce = throttle * engineForce / wheelCount * std::clamp((limit - towards) / 1.0f, 0.0f, 1.0f);
		}
		else
			alongForce = -alongSpeed * massShare * 0.15f;

		// a tire can't do more than its load allows
		{
			const float total = std::sqrt(sideForce * sideForce + alongForce * alongForce);
			const float limit = tireFriction * load;

			if (total > limit && total > 0.0f)
			{
				sideForce *= limit / total;
				alongForce *= limit / total;
			}
		}

		const XMVECTOR force = XMVectorAdd(XMVectorScale(side, sideForce), XMVectorScale(forward, alongForce));

		m_body->AddForceAtPosition(Store(force), Store(XMVectorAdd(point, XMVectorScale(up, forceHeight))));
	}
}

void Vehicle::SetSpeedLimit(float speed)
{
	m_speedLimit = speed;
}

void Vehicle::Teleport(const DirectX::XMFLOAT3& position, float yaw)
{
	m_body->SetPose(position, GetYawRotation(yaw));
	m_body->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
	m_body->SetAngularVelocity({ 0.0f, 0.0f, 0.0f });
	m_previousPose = m_body->GetPose();
}

void Vehicle::StorePose()
{
	m_previousPose = m_body->GetPose();
}

PhysicsBody& Vehicle::GetBody() const
{
	return *m_body;
}

PhysicsPose Vehicle::GetInterpolatedPose(float alpha) const
{
	const PhysicsPose current = m_body->GetPose();
	PhysicsPose result;

	XMStoreFloat3(&result.position, XMVectorLerp(XMLoadFloat3(&m_previousPose.position), XMLoadFloat3(&current.position), alpha));
	XMStoreFloat4(&result.rotation, XMQuaternionSlerp(XMLoadFloat4(&m_previousPose.rotation), XMLoadFloat4(&current.rotation), alpha));

	return result;
}

PhysicsPose Vehicle::GetWheelPose(unsigned int wheel) const
{
	const Wheel& data = m_wheels.at(wheel);

	PhysicsPose result;
	result.position = { data.attachment.x, data.attachment.y - data.length, data.attachment.z };

	// rolls around its axle, then turns with the steering
	XMStoreFloat4(&result.rotation, XMQuaternionMultiply(
		XMQuaternionRotationRollPitchYaw(data.spin, 0.0f, 0.0f),
		XMQuaternionRotationRollPitchYaw(0.0f, data.steerAngle, 0.0f)));

	return result;
}

bool Vehicle::IsWheelOnGround(unsigned int wheel) const
{
	return m_wheels.at(wheel).isOnGround;
}

float Vehicle::GetForwardSpeed() const
{
	const PhysicsPose pose = m_body->GetPose();
	const XMFLOAT3 velocity = m_body->GetLinearVelocity();

	return Dot(XMLoadFloat3(&velocity), XMVector3Rotate(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), XMLoadFloat4(&pose.rotation)));
}
