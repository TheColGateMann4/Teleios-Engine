#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioClip.h"
#include "Audio/AudioTypes.h"

// internal to the Steam Audio backend
// holds no library objects, so a clip can outlive its system
class SteamAudioClip : public AudioClip
{
public:
	static constexpr unsigned int maxChannelCount = 8;

public:
	// decodes the whole file or only checks it, depending on mode
	static std::shared_ptr<SteamAudioClip> Load(const std::string& path, AudioLoadMode mode, unsigned int engineSampleRate);

	static std::shared_ptr<SteamAudioClip> Create(std::span<const float> samples, unsigned int channelCount, unsigned int sampleRate, unsigned int engineSampleRate);

public:
	virtual unsigned int GetChannelCount() const override;
	virtual unsigned int GetSampleRate() const override;
	virtual float GetDuration() const override;

public: // used by sources
	bool IsStreamed() const;
	const std::string& GetPath() const;

	// interleaved, at the data rate. Empty for streamed clips
	const std::vector<float>& GetSamples() const;
	unsigned int GetDataSampleRate() const;

private:
	unsigned int m_channelCount = 0;
	unsigned int m_sampleRate = 0;
	unsigned int m_dataSampleRate = 0;
	float m_duration = 0.0f;
	bool m_isStreamed = false;
	std::string m_path;
	std::vector<float> m_samples;
};
