#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsShape.h"
#include <DirectXMath.h>

// units are metres, seconds and kilograms

class PhysicsBody;

enum class PhysicsMotionType
{
	Static,
	Kinematic,
	Dynamic
};

// axes of the world along or around which a body can't move
struct PhysicsAxisLock
{
	bool linearX = false;
	bool linearY = false;
	bool linearZ = false;

	bool angularX = false;
	bool angularY = false;
	bool angularZ = false;
};

struct PhysicsBodyDescription
{
	std::shared_ptr<const PhysicsShape> shape; // required
	PhysicsMotionType motionType = PhysicsMotionType::Dynamic;

	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // quaternion

	float mass = 1.0f; // used by dynamic and kinematic bodies

	// used by dynamic and kinematic bodies
	std::optional<DirectX::XMFLOAT3> centerOfMass; // local, calculated from the shapes when empty
	float linearDamping = 0.0f;
	float angularDamping = 0.05f;
	bool gravityEnabled = true;
	PhysicsAxisLock lockedAxes;

	unsigned int layer = 0; // 0 - 31
	bool isTrigger = false;

	// contacts are reported for a pair if at least one of its bodies has this, triggers always report
	bool reportsContacts = false;

	float friction = 0.6f;
	float restitution = 0.0f;

	// of dynamic bodies, the defaults of the engine when empty
	std::optional<float> sleepThreshold; // a body whose mass normalized kinetic energy stays below it falls asleep
	std::optional<float> maxDepenetrationVelocity; // how fast it is pushed out of what it overlaps, in metres per second

	void* userData = nullptr;
};

struct PhysicsPose
{
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
};

struct PhysicsQueryFilter
{
	unsigned int layerMask = 0xFFFFFFFF; // bit n enables layer n
	bool includeTriggers = false;
	const PhysicsBody* ignoredBody = nullptr; // never found, for the body which asks
};

struct PhysicsRaycastHit
{
	PhysicsBody* body = nullptr; // not owned
	DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 0.0f, 0.0f };
	float distance = 0.0f;
	unsigned int partIndex = 0; // part of the compound shape of the body, 0 for other shapes
};

// events are for pairs of bodies: touching parts of compound shapes are counted, only the first and the last one report

// triggers don't notice other triggers, and static triggers don't notice static bodies
struct PhysicsTriggerEvent
{
	PhysicsBody* trigger = nullptr; // not owned, null when it was destroyed
	PhysicsBody* other = nullptr; // same
	void* triggerUserData = nullptr; // kept also when the body is gone
	void* otherUserData = nullptr;
	bool hasEntered = false; // false: left
};

// there are no contacts of static and kinematic bodies with each other
struct PhysicsContactEvent
{
	PhysicsBody* bodyA = nullptr; // not owned, null when it was destroyed, created before bodyB
	PhysicsBody* bodyB = nullptr; // same
	void* userDataA = nullptr; // kept also when the body is gone
	void* userDataB = nullptr;
	bool hasBegun = false; // false: ended

	// only when it has begun
	DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f }; // average of the contact points, weighted by their impulses
	DirectX::XMFLOAT3 normal = { 0.0f, 0.0f, 0.0f }; // from B to A
	float impulse = 0.0f; // sum over the contact points, in newton seconds, with what the next step needs to finish the impact
};

// moving the asking shape by direction * depth separates it from the part of the body
struct PhysicsPenetration
{
	PhysicsBody* body = nullptr; // not owned
	unsigned int partIndex = 0;
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 0.0f };
	float depth = 0.0f;
};
