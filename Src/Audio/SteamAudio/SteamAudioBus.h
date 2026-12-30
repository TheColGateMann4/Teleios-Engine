#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioBus.h"
#include "Audio/SteamAudio/SteamAudioDsp.h"
#include "Audio/SteamAudio/SteamAudioNode.h"

#include <atomic>

class SteamAudioSystem;

// internal to the Steam Audio backend
// sums its inputs, then applies effects, preset, ducking and volume
class SteamAudioBusNode : public SteamAudioNode
{
public:
	SteamAudioBusNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize, bool hasLimiter);
	virtual ~SteamAudioBusNode() override;

public: // game thread
	SteamAudioEffectChain& GetEffects();

	void SetGain(float gain);
	void SetDucking(const SteamAudioBusNode& trigger, const AudioDuckingDescription& description);
	void RemoveDucking(const SteamAudioBusNode& trigger);
	void ClearDucking() noexcept;
	void SetPreset(AudioBusPreset preset, float fadeSeconds);

public: // audio thread and metering
	float GetLevel() const noexcept;

protected:
	virtual void Process(const float* input, float* output, unsigned int frameCount) noexcept override;

private:
	struct DuckingEntry
	{
		DuckingEntry(const SteamAudioBusNode* pTrigger_, const AudioDuckingDescription& description_, float thresholdLinear_, float reductionLinear_, float attackCoeff_, float releaseCoeff_)
			:
			pTrigger(pTrigger_),
			description(description_),
			thresholdLinear(thresholdLinear_),
			reductionLinear(reductionLinear_),
			attackCoeff(attackCoeff_),
			releaseCoeff(releaseCoeff_),
			hold(description_.hold)
		{

		}

		DuckingEntry(const DuckingEntry&) = delete;
		DuckingEntry& operator=(const DuckingEntry&) = delete;

		const SteamAudioBusNode* pTrigger = nullptr;
		AudioDuckingDescription description;
		std::atomic<float> thresholdLinear = 0.0f;
		std::atomic<float> reductionLinear = 1.0f;
		std::atomic<float> attackCoeff = 0.0f;
		std::atomic<float> releaseCoeff = 0.0f;
		std::atomic<float> hold = 0.0f;

		// audio thread only
		float gain = 1.0f;
		float holdRemaining = 0.0f;
		float blockTarget = 1.0f;
		float blockCoeff = 0.0f;
	};

	using DuckingList = std::vector<DuckingEntry*>;

private:
	void PublishDucking();

private:
	const SteamAudioRenderClock& m_clock;
	const unsigned int m_sampleRate;
	SteamAudioEffectChain m_effects;
	std::atomic<float> m_targetGain = 1.0f;
	std::atomic<float> m_level = 0.0f;

	std::vector<std::unique_ptr<DuckingEntry>> m_duckingEntries;
	std::atomic<DuckingList*> m_pDuckingList = nullptr;

	std::unique_ptr<SteamAudioBusPreset> m_preset;
	std::atomic<SteamAudioBusPreset*> m_pPreset = nullptr;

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

	virtual void SetDucking(const AudioBus& triggerBus, const AudioDuckingDescription& description) override;
	virtual void RemoveDucking(const AudioBus& triggerBus) override;

	virtual void SetPreset(AudioBusPreset preset, float fadeSeconds = 0.2f) override;
	virtual AudioBusPreset GetPreset() const override;

	virtual const std::string& GetName() const override;

public: // used by the system
	bool BelongsTo(const SteamAudioSystem& system) const;
	SteamAudioBusNode& GetNode();
	const SteamAudioBusNode& GetNode() const;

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
	AudioBusPreset m_preset = AudioBusPreset::None;
};
