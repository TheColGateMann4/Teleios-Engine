#pragma once
#include "Includes/DirectXIncludes.h"
#include "Audio/AudioGeometry.h"

class Registry;
class TransformComponent;

namespace AudioSceneSystem
{
	// position and rotation of a world matrix, scale is ignored
	AudioPose GetPose(DirectX::XMMATRIX worldMatrix);
	AudioPose GetPose(const TransformComponent& transform);

	// sets the pose of the mesh from the world matrix. What a pose can't hold, such as scale, is applied to the vertices
	void PlaceMesh(AudioMeshDescription& description, DirectX::XMMATRIX worldMatrix);

	// moves sources and movable geometry to their entities
	void ApplyPoses(Registry& registry);
}
