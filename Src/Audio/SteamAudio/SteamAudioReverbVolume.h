#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioReverbVolume.h"
#include "Audio/SteamAudio/SteamAudioDsp.h"
#include "Audio/SteamAudio/SteamAudioNode.h"

#include <atomic>

class SteamAudioSystem;

// internal to the Steam Audio backend
// 100%-wet FDN reverb send node shared across all spatial voices
class SteamAudioReverbNode : public SteamAudioNode
{
public:
	SteamAudioReverbNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate);
	virtual ~SteamAudioReverbNode() override;

public: // game thread
	void SetParameters(float decayTime, float damping, float gain) noexcept;

protected: // audio thread
	virtual void Process(const float* input, float* output, unsigned int frameCount) noexcept override;

private:
	const SteamAudioRenderClock& m_clock;
	SteamAudioReverbCore m_core;

	std::atomic<float> m_targetDecayTime = 1.5f;
	std::atomic<float> m_targetDamping = 0.5f;
	std::atomic<float> m_targetGain = 0.0f;

	float m_gain = 0.0f;
	unsigned int m_tailFrames = 0;
	bool m_isActive = false;
};

class SteamAudioReverbVolume : public AudioReverbVolume
{
public:
	SteamAudioReverbVolume(SteamAudioSystem& system, const AudioReverbVolumeDescription& description);
	virtual ~SteamAudioReverbVolume() override;

public:
	virtual void SetPose(const AudioPose& pose) override;
	virtual AudioPose GetPose() const override;

	virtual void SetHalfExtents(const DirectX::XMFLOAT3& halfExtents) override;
	virtual DirectX::XMFLOAT3 GetHalfExtents() const override;

	virtual void SetDecayTime(float decayTime) override;
	virtual float GetDecayTime() const override;

	virtual void SetDamping(float damping) override;
	virtual float GetDamping() const override;

	virtual void SetWetMix(float wetMix) override;
	virtual float GetWetMix() const override;

	virtual void SetFadeDistance(float fadeDistance) override;
	virtual float GetFadeDistance() const override;

	virtual void SetReflectionsScale(float reflectionsScale) override;
	virtual float GetReflectionsScale() const override;

	virtual void SetPriority(int priority) override;
	virtual int GetPriority() const override;

	virtual void SetEnabled(bool isEnabled) override;
	virtual bool IsEnabled() const override;

public: // used by the system
	float EvaluateWeight(const DirectX::XMFLOAT3& listenerPosition) const noexcept;
	float GetVolumeSize() const noexcept;
	const AudioReverbVolumeDescription& GetDescription() const noexcept;

	// unregisters from the system, afterwards the volume can only be destroyed
	void Detach() noexcept;

private:
	void CheckAttached() const;

private:
	SteamAudioSystem* m_pSystem = nullptr;
	AudioReverbVolumeDescription m_description;
};
