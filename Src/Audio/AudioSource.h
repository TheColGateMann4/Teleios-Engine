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
	// when blocked, the sound also comes around walls and through openings. Needs hasOcclusion
	bool hasPaths = true;
	// reflections are as audible as the sound itself: what blocks the direct sound, or the maximal distance,
	// also turns down the reflections, including the ones which are already ringing
	bool hasReflections = true;
	float reflectionsVolume = 1.0f; // 1 is the normal value, AudioSystem has one for all sources
	int priority = 0; // higher stays active when voices are limited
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
	virtual void Play() = 0; // continues a paused source, starts an ended one again while its tails ring on
	virtual void Pause() = 0; // keeps the position
	virtual void Stop() = 0; // rewinds and cuts tails
	virtual bool IsPlaying() const = 0;

	// seconds into the clip of what is heard, also of paused and virtualized sources. An ended one is at the end
	virtual double GetPosition() const = 0;
	// goes on from there, given back exactly until it does. Past the end loops wrap and others are clamped, and Play
	// starts one which is at the end from the beginning. An ended source is paused then. Heard sounds fade out and in
	virtual void SetPosition(double seconds) = 0;

	virtual void FadeTo(float volume, float seconds) = 0;

	virtual void SetVolume(float volume) = 0;
	virtual float GetVolume() const = 0; // volume which was asked for, also during a fade
	virtual void SetPitch(float pitch) = 0;
	virtual float GetPitch() const = 0;
	// a stream which is playing follows up to 2 s later, what it has already decoded is still heard
	virtual void SetLooping(bool looping) = 0;
	virtual bool IsLooping() const = 0;
	virtual void SetPriority(int priority) = 0;
	virtual int GetPriority() const = 0;
	virtual bool IsVirtualized() const = 0;

public: // space
	// velocity for Doppler comes from successive poses in AudioSystem::Update
	virtual void SetPose(const AudioPose& pose) = 0;
	virtual AudioPose GetPose() const = 0;
	virtual void Teleport(const AudioPose& pose) = 0; // moves without Doppler

	virtual void SetReflectionsVolume(float volume) = 0;
	virtual float GetReflectionsVolume() const = 0;

	// 0 is fully blocked, 1 is free, for debug display
	virtual float GetOcclusion() const = 0;
	// loudness of what arrives around walls, after distance and bends. 0 when the straight line is free, for debug display
	virtual float GetPathLevel() const = 0;
	virtual bool IsUsingCheapSpatial() const = 0;

public: // effects
	virtual void AddEffect(std::shared_ptr<AudioEffect> effect) = 0;
	virtual void RemoveEffect(const AudioEffect& effect) = 0;
	virtual size_t GetEffectCount() const = 0;

public: // mixing
	virtual const AudioBus* GetOutputBus() const = 0; // nullptr: master
};
