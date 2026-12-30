#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

// added with Scene::AddPhysicsBody. Dynamic and kinematic bodies drive the transform of their entity
struct PhysicsComponent
{
	// saved data
	PhysicsBodyDescription description;

	// runtime data
	std::unique_ptr<PhysicsBody> body;
	PhysicsPose previousPose;
	PhysicsPose appliedPose;
};
