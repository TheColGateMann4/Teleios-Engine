#include "AudioSceneSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/TransformComponent.h"

namespace
{
	bool IsSamePose(const AudioPose& first, const AudioPose& second)
	{
		const DirectX::XMVECTOR tolerance = DirectX::XMVectorReplicate(0.00001f);

		return DirectX::XMVector3NearEqual(DirectX::XMLoadFloat3(&first.position), DirectX::XMLoadFloat3(&second.position), tolerance)
			&& DirectX::XMVector4NearEqual(DirectX::XMLoadFloat4(&first.rotation), DirectX::XMLoadFloat4(&second.rotation), tolerance);
	}
}

AudioPose AudioSceneSystem::GetPose(DirectX::XMMATRIX worldMatrix)
{
	AudioPose pose;
	DirectX::XMStoreFloat3(&pose.position, worldMatrix.r[3]);

	// mirroring is always taken out of x, otherwise decomposition may pick another axis after the entity turns
	if (DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(worldMatrix)) < 0.0f)
		worldMatrix.r[0] = DirectX::XMVectorNegate(worldMatrix.r[0]);

	DirectX::XMVECTOR scale, rotation, position;

	// the rotation stays identity if the matrix can't be decomposed
	if (DirectX::XMMatrixDecompose(&scale, &rotation, &position, worldMatrix))
		DirectX::XMStoreFloat4(&pose.rotation, rotation);

	return pose;
}

AudioPose AudioSceneSystem::GetPose(const TransformComponent& transform)
{
	return GetPose(transform.GetWorldTransform());
}

void AudioSceneSystem::PlaceMesh(AudioMeshDescription& description, DirectX::XMMATRIX worldMatrix)
{
	description.pose = GetPose(worldMatrix);

	const DirectX::XMMATRIX poseMatrix =
		DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&description.pose.rotation)) *
		DirectX::XMMatrixTranslation(description.pose.position.x, description.pose.position.y, description.pose.position.z);

	const DirectX::XMMATRIX remaining = worldMatrix * DirectX::XMMatrixInverse(nullptr, poseMatrix);

	for (DirectX::XMFLOAT3& vertex : description.vertices)
		DirectX::XMStoreFloat3(&vertex, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&vertex), remaining));

	// mirroring turns the triangles inside out
	if (DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(remaining)) < 0.0f)
		for (size_t i = 0; i + 2 < description.indices.size(); i += 3)
			std::swap(description.indices[i + 1], description.indices[i + 2]);
}

void AudioSceneSystem::ApplyPoses(Registry& registry)
{
	registry.ForEach<AudioSourceComponent, TransformComponent>([](Entity, AudioSourceComponent& audio, const TransformComponent& transform)
		{
			// none before a clip was chosen
			if (audio.source != nullptr)
				audio.source->SetPose(GetPose(transform));
		});

	registry.ForEach<AudioGeometryComponent, TransformComponent>([](Entity, AudioGeometryComponent& audio, const TransformComponent& transform)
		{
			if (!audio.isMovable)
				return;

			const AudioPose pose = GetPose(transform);

			// a new pose makes the reflections be simulated again
			if (IsSamePose(pose, audio.appliedPose))
				return;

			audio.geometry->SetPose(pose);
			audio.appliedPose = pose;
		});

	registry.ForEach<AudioReverbVolumeComponent, TransformComponent>([](Entity, AudioReverbVolumeComponent& audio, const TransformComponent& transform)
		{
			const AudioPose pose = GetPose(transform);

			if (IsSamePose(pose, audio.appliedPose))
				return;

			audio.volume->SetPose(pose);
			audio.appliedPose = pose;
		});
}
