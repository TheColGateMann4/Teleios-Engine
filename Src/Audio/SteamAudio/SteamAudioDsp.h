#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioEffect.h"
#include "Audio/AudioTypes.h"

#include <atomic>

// internal to the Steam Audio backend
// all processing is done on interleaved stereo at the rate of the system

// counts blocks of the audio thread, so memory it reads can be freed without locking it
class SteamAudioRenderClock
{
public: // audio thread
	void BeginBlock() noexcept;
	void EndBlock() noexcept;

public: // game thread
	// returns when a block which was being rendered has ended
	void Wait() const noexcept;

private:
	std::atomic<unsigned long long> m_sequence = 0; // odd while rendering
};

class SteamAudioProcessor
{
public:
	SteamAudioProcessor() = default;
	SteamAudioProcessor(const SteamAudioProcessor&) = delete;
	SteamAudioProcessor& operator=(const SteamAudioProcessor&) = delete;
	virtual ~SteamAudioProcessor() = default;

public:
	virtual void Process(float* samples, unsigned int frameCount) noexcept = 0;
	virtual void Reset() noexcept = 0;

	// how long output can last after the input ends
	virtual unsigned int GetTailFrames() const noexcept = 0;
};

// effects of a source or bus, changed by the game thread while the audio thread processes it
class SteamAudioEffectChain
{
public:
	SteamAudioEffectChain(const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize);
	SteamAudioEffectChain(const SteamAudioEffectChain&) = delete;
	SteamAudioEffectChain& operator=(const SteamAudioEffectChain&) = delete;
	~SteamAudioEffectChain();

public: // game thread
	void Add(std::shared_ptr<AudioEffect> effect);
	void Remove(const AudioEffect& effect);
	size_t GetCount() const;

public: // audio thread
	void Process(float* samples, unsigned int frameCount) noexcept;
	void Reset() noexcept;
	unsigned int GetTailFrames() const noexcept;

private:
	struct Entry
	{
		std::shared_ptr<AudioEffect> effect;
		std::unique_ptr<SteamAudioProcessor> processor;
		std::vector<float> dry; // input, kept while enabling or disabling
		float wet = 1.0f;
		bool isReset = true;
	};

	using List = std::vector<Entry*>;

private:
	void Publish();

private:
	const SteamAudioRenderClock& m_clock;
	const unsigned int m_sampleRate;
	const unsigned int m_frameSize;

	std::vector<std::unique_ptr<Entry>> m_entries;
	std::atomic<List*> m_pList = nullptr;
};

// keeps peaks of the master bus below 1
class SteamAudioLimiter
{
public:
	SteamAudioLimiter(unsigned int sampleRate);

public:
	void Process(float* samples, unsigned int frameCount) noexcept;

private:
	float m_release = 0.0f;
	float m_gain = 1.0f;
};

// 100%-wet 8-line Hadamard FDN reverb core
class SteamAudioReverbCore
{
public:
	static constexpr unsigned int lineCount = 8;

public:
	SteamAudioReverbCore(unsigned int sampleRate);
	SteamAudioReverbCore(const SteamAudioReverbCore&) = delete;
	SteamAudioReverbCore& operator=(const SteamAudioReverbCore&) = delete;

public:
	void ProcessFrame(float left, float right, const float (&gains)[lineCount], float smoothing, float& wetLeft, float& wetRight) noexcept;
	void ComputeGains(float decayTime, float (&gains)[lineCount]) const noexcept;
	void Reset() noexcept;
	unsigned int GetTailFrames(float decayTime) const noexcept;

private:
	const float m_sampleRate;
	std::vector<float> m_lines[lineCount];
	unsigned int m_positions[lineCount] = {};
	float m_filters[lineCount] = {};
};

// stereo low-pass, reverb wash and attenuation preset for buses
class SteamAudioBusPreset
{
public:
	SteamAudioBusPreset(unsigned int sampleRate);
	SteamAudioBusPreset(const SteamAudioBusPreset&) = delete;
	SteamAudioBusPreset& operator=(const SteamAudioBusPreset&) = delete;

public: // game thread
	void SetPreset(AudioBusPreset preset, float fadeSeconds);

public: // audio thread
	void Process(float* samples, unsigned int frameCount) noexcept;
	void Reset() noexcept;

private:
	void SetCoefficients(float cutoff) noexcept;

private:
	static constexpr unsigned int stepSize = 32;

	const float m_sampleRate;

	std::atomic<float> m_targetMix = 0.0f;
	std::atomic<float> m_targetCutoff = 500.0f;
	std::atomic<float> m_targetGain = 1.0f;
	std::atomic<float> m_targetDecayTime = 0.8f;
	std::atomic<float> m_targetDamping = 0.85f;
	std::atomic<float> m_targetWetMix = 0.22f;
	std::atomic<float> m_fadeSeconds = 0.2f;

	SteamAudioReverbCore m_reverb;
	float m_mix = 0.0f;
	float m_cutoff = 0.0f;
	float m_gain = 1.0f;
	float m_wetMix = 0.0f;
	bool m_hasState = false;

	float m_b0 = 0.0f;
	float m_b1 = 0.0f;
	float m_b2 = 0.0f;
	float m_a1 = 0.0f;
	float m_a2 = 0.0f;
	float m_state[2][2] = {};
};
