#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Physics/PhysicsTypes.h"
#include "Scene/ComponentTypes.h"

struct PhysicsComponent;

// how ComponentAccess shows and changes physics bodies: the object holds the shape itself, where a scene file holds an
// index into its table of shapes. What PhysX can't change on a living body makes the body again
namespace PhysicsBodyEditing
{
	// sets the functions for editing of the type of bodies
	void Extend(ComponentType& type);

	// a body gives a pose which was set back with rounding errors. If it differs from the last known one only by those,
	// the known one is returned
	PhysicsPose GetSavedPose(const PhysicsComponent& physics);

	// whether the poses differ by no more than such rounding errors
	bool IsSamePose(const PhysicsPose& first, const PhysicsPose& second);

	// puts the body of the entity and its transform to a pose, for an editor which moves an object. Velocities stay, and its
	// joints to the world go along
	void Move(Scene& scene, Entity entity, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation);
}
