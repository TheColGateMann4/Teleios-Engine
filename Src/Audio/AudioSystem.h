#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioBus.h"
#include "Audio/AudioClip.h"
#include "Audio/AudioGeometry.h"
#include "Audio/AudioReverbVolume.h"
#include "Audio/AudioSource.h"
#include "Audio/AudioTypes.h"
#include "Graphics/Core/PreparedResources.h"

class AudioSystemOptions
{
public:
	unsigned int GetSampleRate() const;
	unsigned int GetFrameSize() const;
	AudioOutputMode GetOutputMode() const;
	bool IsOffline() const;

	unsigned int GetReflectionRayCount() const;
	unsigned int GetReflectionBounceCount() const;
	float GetReflectionDuration() const;
	unsigned int GetMaxReflectingSources() const;
	unsigned int GetSimulationThreadCount() const;
	float GetReflectionsVolume() const;
	bool ArePathsEnabled() const;
	unsigned int GetMaxActiveVoices() const;
	float GetHrtfMaxDistance() const;
	float GetDetailedSimulationDistance() const;

public:
	void SetSampleRate(unsigned int sampleRate);
	void SetFrameSize(unsigned int frameSize); // samples processed at once
	void SetOutputMode(AudioOutputMode outputMode);
	void SetOffline(bool isOffline); // no device, samples are pulled with AudioSystem::Render
	void SetReflectionRayCount(unsigned int rayCount);
	void SetReflectionBounceCount(unsigned int bounceCount);
	void SetReflectionDuration(float duration); // in seconds
	void SetMaxReflectingSources(unsigned int maxReflectingSources); // 0 turns reflections off
	void SetSimulationThreadCount(unsigned int threadCount);
	void SetReflectionsVolume(float volume); // of all reflections, multiplied with the volume of each source
	void SetPathsEnabled(bool isEnabled); // sound going around walls and through openings
	void SetMaxActiveVoices(unsigned int maxActiveVoices);
	// beyond this distance in Headphones mode, smoothly falls back from HRTF to stereo panning
	void SetHrtfMaxDistance(float hrtfMaxDistance);
	// beyond this distance, skips pathfinding, disables transmission, and switches volumetric occlusion to raycast
	void SetDetailedSimulationDistance(float detailedSimulationDistance);

private:
	unsigned int m_sampleRate = 48000;
	unsigned int m_frameSize = 512;
	AudioOutputMode m_outputMode = AudioOutputMode::Headphones;
	bool m_isOffline = false;
	unsigned int m_reflectionRayCount = 4096;
	unsigned int m_reflectionBounceCount = 16;
	float m_reflectionDuration = 1.5f;
	unsigned int m_maxReflectingSources = 16;
	unsigned int m_simulationThreadCount = 2;
	float m_reflectionsVolume = 0.25f; // higher drowns the direct sound, which gives the direction
	bool m_arePathsEnabled = true;
	unsigned int m_maxActiveVoices = 64;
	float m_hrtfMaxDistance = 40.0f;
	float m_detailedSimulationDistance = 60.0f;
};

// every method has to be called from one thread
// sources, buses and geometry which outlive the system are detached: their methods throw and destroying them is safe
class AudioSystem
{
public:
	static std::unique_ptr<AudioSystem> Create(const AudioSystemOptions& options = {});

	AudioSystem() = default;
	AudioSystem(const AudioSystem&) = delete;
	AudioSystem& operator=(const AudioSystem&) = delete;
	virtual ~AudioSystem() = default;

public:
	// unlike the address never that of a later system, for what is cached per system. Never 0
	std::uint64_t GetInstanceId() const;

public: // once per frame, after objects moved
	virtual void Update(float deltaTime) = 0;
	virtual void SetListener(const AudioPose& pose) = 0;
	virtual void TeleportListener(const AudioPose& pose) = 0; // moves without Doppler
	virtual void SetOutputMode(AudioOutputMode mode) = 0;
	virtual AudioOutputMode GetOutputMode() const = 0;
	virtual void SetReflectionsVolume(float volume) = 0; // live, also for what is ringing
	virtual float GetReflectionsVolume() const = 0;

	// nothing sounds and nothing advances until it is turned off again, sources stay as they are
	virtual void SetPaused(bool isPaused) = 0;
	virtual bool IsPaused() const = 0;

public: // clips
	// path of the source, like "Assets/Audio/Melody.wav", which has to be imported (WAV, FLAC, MP3 or OGG Vorbis).
	// Throws if it isn't. A streamed clip is read from the imported file while it plays
	virtual std::shared_ptr<AudioClip> LoadClip(const std::string& path, AudioLoadMode mode = AudioLoadMode::Decode) = 0;

	// reads and decodes a clip in a job, which the next LoadClip of the same path and mode takes. The handle owns it.
	// Only from the main thread
	virtual PreparedHandle PrepareClip(JobSystem& jobs, const std::string& path, AudioLoadMode mode = AudioLoadMode::Decode,
		JobPriority priority = JobPriority::Background) = 0;

	// samples are interleaved
	virtual std::shared_ptr<AudioClip> CreateClip(std::span<const float> samples, unsigned int channelCount, unsigned int sampleRate) = 0;

public: // objects
	virtual AudioBus& GetMasterBus() = 0;
	virtual std::unique_ptr<AudioBus> CreateBus(const std::string& name, AudioBus* parent = nullptr) = 0;
	virtual std::unique_ptr<AudioSource> CreateSource(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description = {}, const AudioPose& pose = {}) = 0;
	virtual std::unique_ptr<AudioGeometry> CreateGeometry(const AudioMeshDescription& description) = 0;
	virtual std::unique_ptr<AudioReverbVolume> CreateReverbVolume(const AudioReverbVolumeDescription& description) = 0;

	// the system owns the source until it ends
	virtual void PlayOneShot(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description = {}, const AudioPose& pose = {}) = 0;

public:
	virtual bool HasDevice() const = 0;
	virtual unsigned int GetPlayingSourceCount() const = 0;
	virtual AudioDebugStats GetDebugStats() const = 0;
	virtual std::vector<AudioDebugSourceInfo> GetDebugSources() const = 0;

	// offline mode only, writes interleaved stereo
	virtual void Render(std::span<float> stereoSamples) = 0;

private:
	static std::uint64_t CreateInstanceId();

private:
	const std::uint64_t m_instanceId = CreateInstanceId();
};
