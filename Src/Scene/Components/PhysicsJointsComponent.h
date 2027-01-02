#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Physics/PhysicsJoint.h"

// joints of the body of the entity, which is their body A. Scene files, prefabs and fragments keep them.
// Made with PhysicsJoints::Add
struct PhysicsJointsComponent
{
	// of a joint to the world which was moved along with its body, so that moving back gives the same frame again
	struct MoveOrigin
	{
		PhysicsPose body;
		PhysicsPose frame;
		PhysicsPose movedTo; // of the body, a body which is elsewhere was moved by something else
	};

	struct Entry
	{
		std::string name; // for the game to find it again
		Entity bodyB; // null: the world
		std::unique_ptr<PhysicsJoint> joint;

		// used while there is no joint: a broken one of a file, or one which can't act between the bodies as they are
		PhysicsJointState state;

		std::optional<MoveOrigin> moveOrigin; // runtime data
	};

	PhysicsJointsComponent() = default;
	PhysicsJointsComponent(const PhysicsJointsComponent&) = delete;
	PhysicsJointsComponent& operator=(const PhysicsJointsComponent&) = delete;
	PhysicsJointsComponent(PhysicsJointsComponent&&) noexcept = default;
	PhysicsJointsComponent& operator=(PhysicsJointsComponent&&) noexcept = default;

	std::vector<Entry> joints;
};
