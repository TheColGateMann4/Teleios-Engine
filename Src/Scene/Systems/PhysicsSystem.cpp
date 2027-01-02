#include "PhysicsSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/PhysicsBodyEditing.h"
#include "Scene/PhysicsJoints.h"

namespace
{
	void SetTransform(PhysicsComponent& physics, TransformComponent& transform, const PhysicsPose& pose)
	{
		transform.SetPosition(pose.position);
		transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&pose.rotation));

		physics.appliedPose = pose;
	}

	// whether the poses differ by more than rounding, which grows with the distance from the origin
	bool IsMoved(const PhysicsPose& pose, const PhysicsPose& applied)
	{
		const DirectX::XMVECTOR position = DirectX::XMLoadFloat3(&pose.position);
		const float scale = (std::max)({ 1.0f, std::fabs(pose.position.x), std::fabs(pose.position.y), std::fabs(pose.position.z) });

		if (!DirectX::XMVector3NearEqual(position, DirectX::XMLoadFloat3(&applied.position), DirectX::XMVectorReplicate(0.00001f * scale)))
			return true;

		// a quaternion and its negation are the same rotation
		const float dot = DirectX::XMVectorGetX(DirectX::XMVector4Dot(DirectX::XMLoadFloat4(&pose.rotation), DirectX::XMLoadFloat4(&applied.rotation)));

		return std::fabs(dot) < 0.999999f;
	}
}

void PhysicsSystem::StorePreviousPoses(Registry& registry)
{
	registry.ForEach<PhysicsComponent>([](Entity, PhysicsComponent& physics)
		{
			if (physics.body->GetMotionType() != PhysicsMotionType::Static)
				// a sleeping body keeps the pose as it is known, such as the one of a file, which it may give back with rounding errors
				physics.previousPose = physics.body->IsSleeping() ? PhysicsBodyEditing::GetSavedPose(physics) : physics.body->GetPose();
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

void PhysicsSystem::FollowTransforms(Registry& registry)
{
	registry.ForEach<PhysicsComponent, TransformComponent>([&registry](Entity entity, PhysicsComponent& physics, const TransformComponent& transform)
		{
			PhysicsPose pose;
			pose.position = transform.GetPosition();
			DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionNormalize(transform.GetQuaternionRotation()));

			if (!IsMoved(pose, physics.appliedPose))
				return;

			PhysicsBody& body = *physics.body;
			const PhysicsPose from = PhysicsBodyEditing::GetSavedPose(physics);

			body.SetPose(pose.position, pose.rotation);

			if (body.GetMotionType() == PhysicsMotionType::Kinematic)
				body.SetKinematicTarget(pose.position, pose.rotation); // replaces a target which is still pending

			// the values of the entity, not those which the body gives back with rounding errors: saved scenes keep them
			physics.previousPose = pose;
			DirectX::XMStoreFloat4(&physics.previousPose.rotation, transform.GetQuaternionRotation());
			physics.appliedPose = pose;

			PhysicsJoints::FollowBody(registry, entity, from, physics.previousPose);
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
