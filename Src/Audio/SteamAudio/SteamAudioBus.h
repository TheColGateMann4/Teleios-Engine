#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioBus.h"
#include "Audio/SteamAudio/SteamAudioDsp.h"
#include "Audio/SteamAudio/SteamAudioNode.h"

class SteamAudioSystem;

// internal to the Steam Audio backend
// sums its inputs, then applies effects and volume
class SteamAudioBusNode : public SteamAudioNode
{
public:
	SteamAudioBusNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize, bool hasLimiter);
	virtual ~SteamAudioBusNode() override;

public: // game thread
	SteamAudioEffectChain& GetEffects();

	void SetGain(float gain);

protected:
	virtual void Process(const float* input, float* output, unsigned int frameCount) noexcept override;

private:
	const SteamAudioRenderClock& m_clock;
	SteamAudioEffectChain m_effects;
	std::atomic<float> m_targetGain = 1.0f;

	std::optional<SteamAudioLimiter> m_limiter;
	float m_gain = -1.0f; // negative: not processed yet
};

class SteamAudioBus : public AudioBus
{
public:
	// the master bus has no parent
	SteamAudioBus(SteamAudioSystem& system, const std::string& name, SteamAudioBus* pParent);
	virtual ~SteamAudioBus() override;

public:
	virtual void SetVolume(float volume) override;
	virtual float GetVolume() const override;
	virtual void SetMuted(bool muted) override;
	virtual bool IsMuted() const override;

	virtual void AddEffect(std::shared_ptr<AudioEffect> effect) override;
	virtual void RemoveEffect(const AudioEffect& effect) override;

	virtual const std::string& GetName() const override;

public: // used by the system
	bool BelongsTo(const SteamAudioSystem& system) const;
	SteamAudioBusNode& GetNode();

	SteamAudioBus* GetParent() const;
	void SetParent(SteamAudioBus& parent);

	// removes the node, afterwards the bus can only be destroyed
	void Detach();

private:
	void CheckAttached() const;

private:
	SteamAudioSystem* m_pSystem = nullptr;
	SteamAudioBus* m_pParent = nullptr;
	std::unique_ptr<SteamAudioBusNode> m_node;

	std::string m_name;
	float m_volume = 1.0f;
	bool m_isMuted = false;
};
