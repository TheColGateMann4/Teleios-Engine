#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "../Playground/Vehicle.h"

#include <array>
#include <memory>

class Scene;

// the car of the world sample: entities which a region file brings parked, and the vehicle of the playground which
// takes them over. The entities only show the body, which the vehicle owns
class WorldCar
{
public:
	static constexpr const char* name = "Parked car";

	// adds the entities of a car with the given pose, without a body. Its materials have to be registered
	static Entity CreateEntities(Scene& scene, DirectX::XMFLOAT3 position, float yaw);

public:
	// takes over the entities of a parked car
	WorldCar(Scene& scene, PhysicsWorld& world, Entity root);

public:
	// writes the poses of body and wheels into the entities, alpha between the last two steps
	void UpdateEntities(Scene& scene, float alpha);

	// input which follows the main road towards the x of the goal with about that speed
	VehicleInput DriveTo(float goalX, float speed) const;

public:
	Entity GetEntity() const;
	Vehicle& GetVehicle();
	const Vehicle& GetVehicle() const;

private:
	Entity m_root;
	std::array<Entity, Vehicle::wheelCount> m_wheels = {};
	std::unique_ptr<Vehicle> m_vehicle;
};
