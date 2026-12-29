#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"

class SceneObject;

// binds a body of a PhysicsWorld to the transform of a SceneObject
class PhysicsComponent
{
public:
	PhysicsComponent(PhysicsWorld& world, SceneObject& owner, const PhysicsBodyDescription& description);
	PhysicsComponent(const PhysicsComponent&) = delete;
	PhysicsComponent& operator=(const PhysicsComponent&) = delete;

	// only for bodies created by this class or without user data, since it relies on their user data. nullptr for nullptr and bodies without it
	static SceneObject* GetSceneObject(const PhysicsBody* body);

public:
	PhysicsBody& GetBody();
	const PhysicsBody& GetBody() const;

	// moves the body and its owner instantly, without any interpolation
	void Teleport(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation);

public: // synchronization with the owner
	void StorePreviousPose();
	void ApplyToTransform(float alpha);

private:
	void SetTransform(const PhysicsPose& pose);

private:
	SceneObject& m_owner;
	std::unique_ptr<PhysicsBody> m_body;
	PhysicsPose m_previousPose;
	PhysicsPose m_appliedPose;
};
