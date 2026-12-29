#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioEffect.h"
#include "Audio/AudioTypes.h"

class AudioBus;

struct AudioSourceDescription
{
	bool isSpatial = true; // false: played as is, for music and interface sounds
	float volume = 1.0f;
	float pitch = 1.0f;
	bool isLooping = false;
	float minDistance = 1.0f; // full volume up to here, then 1 / distance
	float maxDistance = 100.0f; // silent from here, faded in smoothly before it
	float radius = 0.5f; // size used for soft occlusion
	float directivity = 0.0f; // 0 in all directions, 1 fully along the forward axis
	float dopplerFactor = 1.0f;
	bool hasOcclusion = true;
	bool hasTransmission = true; // sound passing through occluders, needs hasOcclusion
	bool hasAirAbsorption = true;
	bool hasReflections = true;
	float reflectionsVolume = 1.0f;
	AudioBus* bus = nullptr; // nullptr: master
};

// one playing instance of a clip, created by AudioSystem::CreateSource and removed by destroying it
class AudioSource
{
public:
	AudioSource() = default;
	AudioSource(const AudioSource&) = delete;
	AudioSource& operator=(const AudioSource&) = delete;
	virtual ~AudioSource() = default;

public: // playback
	virtual void Play() = 0; // continues a paused source, starts an ended one again
	virtual void Pause() = 0; // keeps the position
	virtual void Stop() = 0; // rewinds and cuts tails
	virtual bool IsPlaying() const = 0;

	virtual void FadeTo(float volume, float seconds) = 0;

	virtual void SetVolume(float volume) = 0;
	virtual float GetVolume() const = 0; // volume which was asked for, also during a fade
	virtual void SetPitch(float pitch) = 0;
	virtual float GetPitch() const = 0;
	virtual void SetLooping(bool looping) = 0;
	virtual bool IsLooping() const = 0;

public: // space
	// velocity for Doppler comes from successive poses in AudioSystem::Update
	virtual void SetPose(const AudioPose& pose) = 0;
	virtual AudioPose GetPose() const = 0;
	virtual void Teleport(const AudioPose& pose) = 0; // moves without Doppler

	virtual void SetReflectionsVolume(float volume) = 0;

	// 0 is fully blocked, 1 is free, for debug display
	virtual float GetOcclusion() const = 0;

public: // effects
	virtual void AddEffect(std::shared_ptr<AudioEffect> effect) = 0;
	virtual void RemoveEffect(const AudioEffect& effect) = 0;
};
