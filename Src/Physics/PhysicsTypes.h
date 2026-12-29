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

struct PhysicsBodyDescription
{
	std::shared_ptr<const PhysicsShape> shape; // required
	PhysicsMotionType motionType = PhysicsMotionType::Dynamic;

	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // quaternion

	float mass = 1.0f; // used by dynamic and kinematic bodies
	unsigned int layer = 0; // 0 - 31
	bool isTrigger = false;

	float friction = 0.6f;
	float restitution = 0.0f;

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
};

struct PhysicsRaycastHit
{
	PhysicsBody* body = nullptr; // not owned
	DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 0.0f, 0.0f };
	float distance = 0.0f;
};
