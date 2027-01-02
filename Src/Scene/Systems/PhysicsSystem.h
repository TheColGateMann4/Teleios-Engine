#pragma once
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"

class Registry;

namespace PhysicsSystem
{
	void StorePreviousPoses(Registry& registry);

	// writes poses of bodies into transforms of their entities, alpha interpolates between the last two steps
	void ApplyPoses(Registry& registry, float alpha);

	// moves the bodies of entities whose transform is no longer the applied pose, without changing transforms and velocities
	void FollowTransforms(Registry& registry);

	// moves the body and its entity instantly, without any interpolation
	void Teleport(Registry& registry, Entity entity, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation);
}
