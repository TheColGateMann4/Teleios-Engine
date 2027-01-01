#include "WorldCar.h"
#include "WorldMap.h"

#include "Macros/ErrorMacros.h"
#include "Scene/EntityFactory.h"
#include "Scene/Scene.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <cmath>

namespace
{
	std::string GetWheelName(unsigned int wheel)
	{
		return "Car wheel " + std::to_string(wheel);
	}
}

Entity WorldCar::CreateEntities(Scene& scene, DirectX::XMFLOAT3 position, float yaw)
{
	const Entity root = EntityFactory::CreatePrimitive(scene, "worldCarPaint", { .type = PrimitiveType::Box, .halfExtents = Vehicle::halfExtents },
		position, EntityFactory::noRotation, name);

	DirectX::XMFLOAT4 rotation;
	DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, yaw, 0.0f));
	scene.GetRegistry().Get<TransformComponent>(root).SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	// positions of children are relative to the body
	const Entity cabin = EntityFactory::CreatePrimitive(scene, "worldCarGlass", { .type = PrimitiveType::Box, .halfExtents = { 0.8f, 0.3f, 0.9f } },
		{ 0.0f, 0.6f, -0.35f }, EntityFactory::noRotation, "Car cabin");
	scene.SetParent(cabin, root);

	PrimitiveDescription wheel = { .type = PrimitiveType::Sphere };
	wheel.radius = Vehicle::wheelRadius;

	for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
	{
		const DirectX::XMFLOAT3 place = { i % 2 == 0 ? -1.0f : 1.0f, -0.4f, i < 2 ? 1.45f : -1.45f };
		const Entity entity = EntityFactory::CreatePrimitive(scene, "worldTire", wheel, place, EntityFactory::noRotation, GetWheelName(i));
		scene.SetParent(entity, root);
	}

	return root;
}

WorldCar::WorldCar(Scene& scene, PhysicsWorld& world, Entity root)
	:
	m_root(root)
{
	const Registry& registry = scene.GetRegistry();

	for (const Entity child : registry.Get<HierarchyComponent>(root).children)
		for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
			if (scene.GetDisplayName(child).starts_with(GetWheelName(i)))
				m_wheels[i] = child;

	for (const Entity wheel : m_wheels)
		THROW_INTERNAL_ERROR_IF("A parked car of the world lacks a wheel", wheel.IsNull());

	const TransformComponent& transform = registry.Get<TransformComponent>(root);

	DirectX::XMFLOAT3 forward;
	DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), transform.GetQuaternionRotation()));

	m_vehicle = std::make_unique<Vehicle>(world, transform.GetPosition(), std::atan2(forward.x, forward.z));
}

void WorldCar::UpdateEntities(Scene& scene, float alpha)
{
	Registry& registry = scene.GetRegistry();

	const PhysicsPose pose = m_vehicle->GetInterpolatedPose(alpha);
	TransformComponent& body = registry.Get<TransformComponent>(m_root);
	body.SetPosition(pose.position);
	body.SetQuaternionRotation(DirectX::XMLoadFloat4(&pose.rotation));

	for (unsigned int i = 0; i < Vehicle::wheelCount; i++)
	{
		const PhysicsPose wheel = m_vehicle->GetWheelPose(i);
		TransformComponent& transform = registry.Get<TransformComponent>(m_wheels[i]);
		transform.SetPosition(wheel.position);
		transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&wheel.rotation));
	}
}

VehicleInput WorldCar::DriveTo(float goalX, float speed) const
{
	const PhysicsPose pose = m_vehicle->GetBody().GetPose();
	const float direction = goalX >= pose.position.x ? 1.0f : -1.0f;

	// the road ahead, further the faster the car is
	const float lookAhead = 6.0f + 0.6f * std::abs(m_vehicle->GetForwardSpeed());
	const float aheadX = pose.position.x + direction * lookAhead;

	DirectX::XMFLOAT3 forward;
	DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), DirectX::XMLoadFloat4(&pose.rotation)));

	const float wanted = std::atan2(aheadX - pose.position.x, WorldMap::GetRoadZ(aheadX) - pose.position.z);
	const float error = std::remainder(wanted - std::atan2(forward.x, forward.z), DirectX::XM_2PI);

	// the angle of the wheels which leads there, of the most the vehicle gives at this speed
	const float wheelAngle = std::atan(2.0f * 2.9f * std::sin(error) / lookAhead);
	const float velocity = m_vehicle->GetForwardSpeed();
	const float lock = 0.55f / (1.0f + velocity * velocity / 64.0f);

	VehicleInput input;
	input.steer = std::clamp(wheelAngle / lock, -1.0f, 1.0f);
	input.throttle = std::clamp((speed - velocity) * 0.5f, 0.0f, 1.0f);

	return input;
}

Entity WorldCar::GetEntity() const
{
	return m_root;
}

Vehicle& WorldCar::GetVehicle()
{
	return *m_vehicle;
}

const Vehicle& WorldCar::GetVehicle() const
{
	return *m_vehicle;
}
