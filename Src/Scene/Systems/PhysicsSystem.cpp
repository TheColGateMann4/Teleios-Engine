#include "PhysicsSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"

namespace
{
	void SetTransform(PhysicsComponent& physics, TransformComponent& transform, const PhysicsPose& pose)
	{
		transform.SetPosition(pose.position);
		transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&pose.rotation));

		physics.appliedPose = pose;
	}
}

void PhysicsSystem::StorePreviousPoses(Registry& registry)
{
	registry.ForEach<PhysicsComponent>([](Entity, PhysicsComponent& physics)
		{
			if (physics.body->GetMotionType() != PhysicsMotionType::Static)
				physics.previousPose = physics.body->GetPose();
		});
}

void PhysicsSystem::ApplyPoses(Registry& registry, float alpha)
{
	registry.ForEach<PhysicsComponent, TransformComponent>([&](Entity, PhysicsComponent& physics, TransformComponent& transform)
		{
			if (physics.body->GetMotionType() == PhysicsMotionType::Static)
				return;

			const PhysicsPose currentPose = physics.body->GetPose();
			PhysicsPose pose;

			DirectX::XMStoreFloat3(&pose.position, DirectX::XMVectorLerp(
				DirectX::XMLoadFloat3(&physics.previousPose.position),
				DirectX::XMLoadFloat3(&currentPose.position),
				alpha));

			DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionSlerp(
				DirectX::XMLoadFloat4(&physics.previousPose.rotation),
				DirectX::XMLoadFloat4(&currentPose.rotation),
				alpha));

			// writing values which differ only by rounding would mark the entity as moved
			const DirectX::XMVECTOR tolerance = DirectX::XMVectorReplicate(0.00001f);

			const bool samePosition = DirectX::XMVector3NearEqual(DirectX::XMLoadFloat3(&pose.position), DirectX::XMLoadFloat3(&physics.appliedPose.position), tolerance);
			const bool sameRotation = DirectX::XMVector4NearEqual(DirectX::XMLoadFloat4(&pose.rotation), DirectX::XMLoadFloat4(&physics.appliedPose.rotation), tolerance);

			if (!samePosition || !sameRotation)
				SetTransform(physics, transform, pose);
		});
}

void PhysicsSystem::Teleport(Registry& registry, Entity entity, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
{
	PhysicsComponent& physics = registry.Get<PhysicsComponent>(entity);
	PhysicsBody& body = *physics.body;

	body.SetPose(position, rotation);

	if (body.GetMotionType() == PhysicsMotionType::Dynamic)
	{
		body.SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
		body.SetAngularVelocity({ 0.0f, 0.0f, 0.0f });
	}
	else if (body.GetMotionType() == PhysicsMotionType::Kinematic)
		body.SetKinematicTarget(position, rotation); // replaces a target which is still pending

	physics.previousPose = body.GetPose();

	SetTransform(physics, registry.Get<TransformComponent>(entity), physics.previousPose);
}
