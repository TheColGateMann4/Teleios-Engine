#include "AudioSystem.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <atomic>

std::unique_ptr<AudioSystem> AudioSystem::Create(const AudioSystemOptions& options)
{
	return std::make_unique<SteamAudioSystem>(options);
}

std::uint64_t AudioSystem::GetInstanceId() const
{
	return m_instanceId;
}

std::uint64_t AudioSystem::CreateInstanceId()
{
	static std::atomic<std::uint64_t> previous = 0;

	return ++previous;
}

unsigned int AudioSystemOptions::GetSampleRate() const
{
	return m_sampleRate;
}

unsigned int AudioSystemOptions::GetFrameSize() const
{
	return m_frameSize;
}

AudioOutputMode AudioSystemOptions::GetOutputMode() const
{
	return m_outputMode;
}

bool AudioSystemOptions::IsOffline() const
{
	return m_isOffline;
}

unsigned int AudioSystemOptions::GetReflectionRayCount() const
{
	return m_reflectionRayCount;
}

unsigned int AudioSystemOptions::GetReflectionBounceCount() const
{
	return m_reflectionBounceCount;
}

float AudioSystemOptions::GetReflectionDuration() const
{
	return m_reflectionDuration;
}

unsigned int AudioSystemOptions::GetMaxReflectingSources() const
{
	return m_maxReflectingSources;
}

float AudioSystemOptions::GetReflectionsVolume() const
{
	return m_reflectionsVolume;
}

unsigned int AudioSystemOptions::GetSimulationThreadCount() const
{
	return m_simulationThreadCount;
}

void AudioSystemOptions::SetSampleRate(unsigned int sampleRate)
{
	m_sampleRate = sampleRate;
}

void AudioSystemOptions::SetFrameSize(unsigned int frameSize)
{
	m_frameSize = frameSize;
}

void AudioSystemOptions::SetOutputMode(AudioOutputMode outputMode)
{
	m_outputMode = outputMode;
}

void AudioSystemOptions::SetOffline(bool isOffline)
{
	m_isOffline = isOffline;
}

void AudioSystemOptions::SetReflectionRayCount(unsigned int rayCount)
{
	m_reflectionRayCount = rayCount;
}

void AudioSystemOptions::SetReflectionBounceCount(unsigned int bounceCount)
{
	m_reflectionBounceCount = bounceCount;
}

void AudioSystemOptions::SetReflectionDuration(float duration)
{
	m_reflectionDuration = duration;
}

void AudioSystemOptions::SetMaxReflectingSources(unsigned int maxReflectingSources)
{
	m_maxReflectingSources = maxReflectingSources;
}

void AudioSystemOptions::SetReflectionsVolume(float volume)
{
	m_reflectionsVolume = volume;
}

void AudioSystemOptions::SetSimulationThreadCount(unsigned int threadCount)
{
	m_simulationThreadCount = threadCount;
}

bool AudioSystemOptions::ArePathsEnabled() const
{
	return m_arePathsEnabled;
}

void AudioSystemOptions::SetPathsEnabled(bool isEnabled)
{
	m_arePathsEnabled = isEnabled;
}

unsigned int AudioSystemOptions::GetMaxActiveVoices() const
{
	return m_maxActiveVoices;
}

float AudioSystemOptions::GetHrtfMaxDistance() const
{
	return m_hrtfMaxDistance;
}

float AudioSystemOptions::GetDetailedSimulationDistance() const
{
	return m_detailedSimulationDistance;
}

void AudioSystemOptions::SetMaxActiveVoices(unsigned int maxActiveVoices)
{
	THROW_INTERNAL_ERROR_IF("Max active voices has to be at least 1", maxActiveVoices == 0);

	m_maxActiveVoices = maxActiveVoices;
}

void AudioSystemOptions::SetHrtfMaxDistance(float hrtfMaxDistance)
{
	THROW_INTERNAL_ERROR_IF("HRTF max distance has to be zero or positive", !(hrtfMaxDistance >= 0.0f) || !std::isfinite(hrtfMaxDistance));

	m_hrtfMaxDistance = hrtfMaxDistance;
}

void AudioSystemOptions::SetDetailedSimulationDistance(float detailedSimulationDistance)
{
	THROW_INTERNAL_ERROR_IF("Detailed simulation distance has to be zero or positive", !(detailedSimulationDistance >= 0.0f) || !std::isfinite(detailedSimulationDistance));

	m_detailedSimulationDistance = detailedSimulationDistance;
}
