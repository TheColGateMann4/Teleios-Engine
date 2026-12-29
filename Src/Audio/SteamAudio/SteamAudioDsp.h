#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioEffect.h"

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
