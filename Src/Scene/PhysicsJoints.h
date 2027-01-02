#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentTypes.h"

#include <span>

class Registry;
class Scene;

// joints between the bodies of entities which are saved with them, see PhysicsJointsComponent. Joints which are made
// with PhysicsWorld belong to the game, and saving reports those of bodies of entities
namespace PhysicsJoints
{
	constexpr const char* typeName = "PhysicsJoints"; // of the component type, written into files

	// the body of entityA to the one of entityB, or to the world if that is null. bodyA, bodyB and userData of the
	// description are set from the entities, userData is entityA.ToUserData()
	PhysicsFixedJoint& Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsFixedJointDescription description, std::string name = {});
	PhysicsHingeJoint& Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsHingeJointDescription description, std::string name = {});
	PhysicsSliderJoint& Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsSliderJointDescription description, std::string name = {});
	PhysicsBallJoint& Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsBallJointDescription description, std::string name = {});
	PhysicsDistanceJoint& Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsDistanceJointDescription description, std::string name = {});

	// the first joint of the entity with the name, nullptr without one or while it can't act. The pointer is only good
	// until the body of one of the two entities is made again or removed, since Reconnect makes a new joint: ask again then
	PhysicsJoint* Find(Scene& scene, Entity entity, std::string_view name);

	// same, nullptr for a joint of another type
	template<class Joint>
	Joint* FindAs(Scene& scene, Entity entity, std::string_view name)
	{
		return dynamic_cast<Joint*>(Find(scene, entity, name));
	}

	// destroys the first joint of the entity with the name, false without one
	bool Remove(Scene& scene, Entity entity, std::string_view name);

	// used by the engine
	// after the body of the entity was made again: makes the joints of it and to it again
	void Reconnect(Scene& scene, PhysicsWorld& world, Entity entity);

	// after the body of the entity was moved without simulation: its joints to the world go along
	void FollowBody(Registry& registry, Entity entity, const PhysicsPose& from, const PhysicsPose& to);

	// the pose after the rigid motion which takes 'from' to 'to'
	PhysicsPose MovePose(const PhysicsPose& pose, const PhysicsPose& from, const PhysicsPose& to);

	// whether the motion types of the bodies allow a joint, bodyB is null for the world
	bool CanJoin(const PhysicsBody& bodyA, const PhysicsBody* bodyB);

	// joints of the bodies of these entities which no PhysicsJointsComponent holds
	void ReportUnsaved(const Scene& scene, std::span<const Entity> entities, std::vector<std::string>& issues);

	ComponentType CreateComponentType();
}
