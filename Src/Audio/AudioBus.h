#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioEffect.h"
#include "Audio/AudioTypes.h"

// mixes sources and other buses together, created by AudioSystem::CreateBus
// sources and child buses of a destroyed bus move to the master bus
class AudioBus
{
public:
	AudioBus() = default;
	AudioBus(const AudioBus&) = delete;
	AudioBus& operator=(const AudioBus&) = delete;
	virtual ~AudioBus() = default;

public:
	// volume and mute apply after the effects
	virtual void SetVolume(float volume) = 0;
	virtual float GetVolume() const = 0;
	virtual void SetMuted(bool muted) = 0;
	virtual bool IsMuted() const = 0;

	// effects run in the order they were added, on the mix. Echo and reverb here don't follow single sources,
	// their tails keep their place when a source moves away or is blocked. Add them to the source for that
	virtual void AddEffect(std::shared_ptr<AudioEffect> effect) = 0;
	virtual void RemoveEffect(const AudioEffect& effect) = 0;

	// lowers this bus while the trigger bus plays above its threshold
	virtual void SetDucking(const AudioBus& triggerBus, const AudioDuckingDescription& description) = 0;
	virtual void RemoveDucking(const AudioBus& triggerBus) = 0;

	virtual void SetPreset(AudioBusPreset preset, float fadeSeconds = 0.2f) = 0;
	virtual AudioBusPreset GetPreset() const = 0;

	virtual const std::string& GetName() const = 0;
};
