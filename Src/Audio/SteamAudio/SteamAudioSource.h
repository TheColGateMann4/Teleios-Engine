#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioSource.h"
#include "Audio/SteamAudio/SteamAudioSimulation.h"
#include "Audio/SteamAudio/SteamAudioVoice.h"

class SteamAudioBus;
class SteamAudioSystem;

// internal to the Steam Audio backend
class SteamAudioSource : public AudioSource
{
public:
	// what a source needs to know about the listener
	struct Listener
	{
		AudioPose pose;
		DirectX::XMFLOAT3 velocity{};
		IPLCoordinateSpace3 space = {};
	};

public:
	SteamAudioSource(SteamAudioSystem& system, std::shared_ptr<SteamAudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose, SteamAudioBus& bus);
	virtual ~SteamAudioSource() override;

public: // playback
	virtual void Play() override;
	virtual void Pause() override;
	virtual void Stop() override;
	virtual bool IsPlaying() const override;

	virtual void FadeTo(float volume, float seconds) override;

	virtual void SetVolume(float volume) override;
	virtual float GetVolume() const override;
	virtual void SetPitch(float pitch) override;
	virtual float GetPitch() const override;
	virtual void SetLooping(bool looping) override;
	virtual bool IsLooping() const override;

public: // space
	virtual void SetPose(const AudioPose& pose) override;
	virtual AudioPose GetPose() const override;
	virtual void Teleport(const AudioPose& pose) override;

	virtual void SetReflectionsVolume(float volume) override;
	virtual float GetOcclusion() const override;

public: // effects
	virtual void AddEffect(std::shared_ptr<AudioEffect> effect) override;
	virtual void RemoveEffect(const AudioEffect& effect) override;

public: // used by the system
	bool IsFinished() const;
	SteamAudioBus* GetBus() const;
	void SetBus(SteamAudioBus& bus);

	// distance and velocity from the newest poses
	void UpdateSpatial(const Listener& listener, float deltaTime);

	// false when nothing of the source can be heard or simulated
	bool NeedsDirectSimulation() const;
	bool CanReflect() const;
	float GetDistance() const;
	SteamAudioSimulation::Emitter* GetEmitter() const;

	IPLSimulationInputs GetSimulationInputs() const;
	void SetDirectResults(const IPLDirectEffectParams& results);

	// sends results to the audio thread
	void Publish(const Listener& listener, bool isReady);

	// releases everything, afterwards the source can only be destroyed
	void Detach() noexcept;

private:
	void CheckAttached() const;

private:
	SteamAudioSystem* m_pSystem = nullptr;
	SteamAudioBus* m_pBus = nullptr;
	std::unique_ptr<SteamAudioVoice> m_voice;
	SteamAudioSimulation::Emitter* m_pEmitter = nullptr; // nullptr for sources which are not spatial

	AudioSourceDescription m_description;
	AudioPose m_pose;
	DirectX::XMFLOAT3 m_previousPosition{};

	float m_distance = 0.0f;
	float m_distanceFade = 1.0f;
	float m_distanceGain = 1.0f;
	float m_doppler = 1.0f;
	float m_occlusion = 1.0f;
	float m_transmission[3] = { 1.0f, 1.0f, 1.0f };
	float m_airAbsorption[3] = { 1.0f, 1.0f, 1.0f };
};
