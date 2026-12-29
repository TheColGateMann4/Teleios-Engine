#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioTypes.h"

#include <phonon.h>

// internal to the Steam Audio backend
namespace SteamAudioConversions
{
	// engine is left-handed with +Z forward, Steam Audio right-handed with -Z forward
	// this is the only place where the two are converted
	IPLVector3 ToIpl(const DirectX::XMFLOAT3& vector);

	// rotation of the returned pose is normalized, throws on values which are not finite
	AudioPose CheckPose(const AudioPose& pose);

	// right, up, ahead and origin of a pose
	IPLCoordinateSpace3 ToCoordinateSpace(const AudioPose& pose);

	// transform of a mesh whose vertices went through ToIpl
	IPLMatrix4x4 ToMatrix(const AudioPose& pose);

	void CheckStatus(IPLerror status, const char* message);
}
