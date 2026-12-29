#include "SteamAudioConversions.h"
#include "Macros/ErrorMacros.h"

namespace
{
	DirectX::XMFLOAT3 Rotate(const DirectX::XMFLOAT3& vector, const DirectX::XMFLOAT4& rotation)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, DirectX::XMVector3Rotate(DirectX::XMLoadFloat3(&vector), DirectX::XMLoadFloat4(&rotation)));

		return result;
	}
}

IPLVector3 SteamAudioConversions::ToIpl(const DirectX::XMFLOAT3& vector)
{
	return { vector.x, vector.y, -vector.z };
}

AudioPose SteamAudioConversions::CheckPose(const AudioPose& pose)
{
	const DirectX::XMFLOAT3& position = pose.position;
	const DirectX::XMFLOAT4& rotation = pose.rotation;

	THROW_INTERNAL_ERROR_IF("Audio position has to be finite", !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z));

	const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z + rotation.w * rotation.w;

	THROW_INTERNAL_ERROR_IF("Audio rotation has to be a finite quaternion of non zero length", !std::isfinite(lengthSquared) || !(lengthSquared > 1.0e-8f));

	AudioPose result = pose;
	DirectX::XMStoreFloat4(&result.rotation, DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&rotation)));

	return result;
}

IPLCoordinateSpace3 SteamAudioConversions::ToCoordinateSpace(const AudioPose& pose)
{
	IPLCoordinateSpace3 result = {};
	result.right = ToIpl(Rotate({ 1.0f, 0.0f, 0.0f }, pose.rotation));
	result.up = ToIpl(Rotate({ 0.0f, 1.0f, 0.0f }, pose.rotation));
	result.ahead = ToIpl(Rotate({ 0.0f, 0.0f, 1.0f }, pose.rotation));
	result.origin = ToIpl(pose.position);

	return result;
}

IPLMatrix4x4 SteamAudioConversions::ToMatrix(const AudioPose& pose)
{
	const IPLCoordinateSpace3 space = ToCoordinateSpace(pose);

	// columns are images of the axes, +Z of Steam Audio points backwards
	const IPLVector3 back = { -space.ahead.x, -space.ahead.y, -space.ahead.z };

	return { {
		{ space.right.x, space.up.x, back.x, space.origin.x },
		{ space.right.y, space.up.y, back.y, space.origin.y },
		{ space.right.z, space.up.z, back.z, space.origin.z },
		{ 0.0f, 0.0f, 0.0f, 1.0f }
	} };
}

void SteamAudioConversions::CheckStatus(IPLerror status, const char* message)
{
	THROW_INTERNAL_ERROR_IF(message, status != IPL_STATUS_SUCCESS);
}
