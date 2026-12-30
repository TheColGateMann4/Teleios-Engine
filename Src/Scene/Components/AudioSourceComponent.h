#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioSystem.h"

// added with Scene::AddAudioSource. The source follows the world transform of its entity
struct AudioSourceComponent
{
	AudioSourceComponent() = default;
	AudioSourceComponent(AudioSourceComponent&&) noexcept = default;
	AudioSourceComponent& operator=(AudioSourceComponent&&) noexcept = default;
	AudioSourceComponent(const AudioSourceComponent&) = delete;
	AudioSourceComponent& operator=(const AudioSourceComponent&) = delete;

	// saved data
	AudioSourceDescription description;

	// runtime data
	std::shared_ptr<AudioClip> clip;
	std::unique_ptr<AudioSource> source;
};
