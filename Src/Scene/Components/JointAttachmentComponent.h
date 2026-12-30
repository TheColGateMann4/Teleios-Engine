#pragma once
#include "Includes/DirectXIncludes.h"
#include "Ecs/Entity.h"

#include <cstdint>

// an entity which follows a joint of an animator. AnimationSystem overwrites its transform
struct JointAttachmentComponent
{
	Entity animator;
	std::uint32_t joint = 0;
	DirectX::XMMATRIX offset = DirectX::XMMatrixIdentity(); // relative to the joint

	// runtime data
	std::uint64_t appliedPoseRevision = 0; // set to 0 after changing the data above
};
