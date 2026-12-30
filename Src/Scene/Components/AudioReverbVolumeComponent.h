#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioReverbVolume.h"

// added with Scene::AddAudioReverbVolume. Follows the world transform of its entity, without its scale
struct AudioReverbVolumeComponent
{
	AudioReverbVolumeComponent() = default;
	AudioReverbVolumeComponent(AudioReverbVolumeComponent&&) noexcept = default;
	AudioReverbVolumeComponent& operator=(AudioReverbVolumeComponent&&) noexcept = default;
	AudioReverbVolumeComponent(const AudioReverbVolumeComponent&) = delete;
	AudioReverbVolumeComponent& operator=(const AudioReverbVolumeComponent&) = delete;

	// saved data
	AudioReverbVolumeDescription description;

	// runtime data
	std::unique_ptr<AudioReverbVolume> volume;
	AudioPose appliedPose;
};
