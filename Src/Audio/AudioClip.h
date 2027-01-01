#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioTypes.h"

// sound data which any number of sources can play, keeps working after its system is destroyed
class AudioClip
{
public:
	AudioClip() = default;
	AudioClip(const AudioClip&) = delete;
	AudioClip& operator=(const AudioClip&) = delete;
	virtual ~AudioClip() = default;

public:
	virtual unsigned int GetChannelCount() const = 0;

	// rate of the file or samples the clip was made of, data is resampled to the rate of the system
	virtual unsigned int GetSampleRate() const = 0;

	virtual float GetDuration() const = 0; // in seconds

	// of the source file, empty for clips made from samples
	virtual const std::string& GetPath() const = 0;
	virtual AudioLoadMode GetLoadMode() const = 0;
};
