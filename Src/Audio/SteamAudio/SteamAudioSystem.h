#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioSystem.h"
#include "Audio/SteamAudio/SteamAudioBus.h"
#include "Audio/SteamAudio/SteamAudioSimulation.h"
#include "Audio/SteamAudio/SteamAudioSource.h"

class AudioPathfinder;
class SteamAudioGeometry;
class SteamAudioReverbNode;
class SteamAudioReverbVolume;

// internal to the Steam Audio backend
class SteamAudioSystem : public AudioSystem
{
public:
	SteamAudioSystem(const AudioSystemOptions& options);
	virtual ~SteamAudioSystem() override;

public:
	virtual void Update(float deltaTime) override;
	virtual void SetListener(const AudioPose& pose) override;
	virtual void TeleportListener(const AudioPose& pose) override;
	virtual void SetOutputMode(AudioOutputMode mode) override;
	virtual AudioOutputMode GetOutputMode() const override;
	virtual void SetReflectionsVolume(float volume) override;
	virtual float GetReflectionsVolume() const override;
	virtual void SetPaused(bool isPaused) override;
	virtual bool IsPaused() const override;

	virtual std::shared_ptr<AudioClip> LoadClip(const std::string& path, AudioLoadMode mode) override;
	virtual PreparedHandle PrepareClip(JobSystem& jobs, const std::string& path, AudioLoadMode mode, JobPriority priority) override;
	virtual std::shared_ptr<AudioClip> CreateClip(std::span<const float> samples, unsigned int channelCount, unsigned int sampleRate) override;

	virtual AudioBus& GetMasterBus() override;
	virtual std::unique_ptr<AudioBus> CreateBus(const std::string& name, AudioBus* parent) override;
	virtual std::unique_ptr<AudioSource> CreateSource(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose) override;
	virtual std::unique_ptr<AudioGeometry> CreateGeometry(const AudioMeshDescription& description) override;
	virtual std::unique_ptr<AudioReverbVolume> CreateReverbVolume(const AudioReverbVolumeDescription& description) override;

	virtual void PlayOneShot(std::shared_ptr<AudioClip> clip, const AudioSourceDescription& description, const AudioPose& pose) override;

	virtual bool HasDevice() const override;
	virtual unsigned int GetPlayingSourceCount() const override;
	virtual AudioDebugStats GetDebugStats() const override;
	virtual std::vector<AudioDebugSourceInfo> GetDebugSources() const override;
	virtual void Render(std::span<float> stereoSamples) override;

public: // used by sources, buses and geometry
	const AudioSystemOptions& GetOptions() const;
	const SteamAudioVoiceContext& GetVoiceContext() const;
	SteamAudioSimulation& GetSimulation();
	bool HasReflections() const;
	AudioPathfinder* GetPathfinder(); // nullptr when paths are turned off

	std::unique_ptr<SteamAudioBusNode> CreateBusNode(bool isMaster);
	void RemoveBus(SteamAudioBus& bus) noexcept;

	void RegisterSource(SteamAudioSource& source);
	void UnregisterSource(SteamAudioSource& source) noexcept;
	void RegisterGeometry(SteamAudioGeometry& geometry);
	void UnregisterGeometry(SteamAudioGeometry& geometry) noexcept;

	SteamAudioReverbNode& GetReverbNode();
	void RegisterReverbVolume(SteamAudioReverbVolume& volume);
	void UnregisterReverbVolume(SteamAudioReverbVolume& volume) noexcept;
	float GetActiveReverbOverrideWeight() const noexcept;

private: // library objects, each releases itself so a failing constructor leaves nothing behind
	struct Context
	{
		~Context();

		IPLContext context = nullptr;
		IPLHRTF hrtf = nullptr;
	};

	struct Mixer
	{
		~Mixer();

		ma_resource_manager resourceManager = {};
		ma_engine engine = {};
		bool hasResourceManager = false;
		bool hasEngine = false;
	};

	struct Device
	{
		~Device();

		ma_context context = {};
		ma_device device = {};
		bool hasContext = false;
		bool hasDevice = false;
	};

private:
	void CreateContext();
	void CreateMixer();
	void CreateDevice();
	bool OpenDevice(bool isSilent);
	void UpdateVoiceBudget();
	void RecordAudioThreadTime(float milliseconds) noexcept;

	std::shared_ptr<SteamAudioClip> CheckClip(const std::shared_ptr<AudioClip>& clip) const;
	SteamAudioBus& GetBus(AudioBus* bus) const;
	SteamAudioSource::Listener GetListener() const;

	// audio thread. Fills silence while paused, without the graph moving on
	void MixDevice(float* output, unsigned int frameCount) noexcept;

	static void OnDeviceData(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);

private:
	const AudioSystemOptions m_options;
	PreparedResources m_preparedClips;
	std::atomic<AudioOutputMode> m_outputMode;
	float m_reflectionsVolume; // reaches the audio thread with the parameters of the voices
	std::atomic<bool> m_isPaused = false;

	// of the device, for the ramps into and out of a pause. Used by the audio thread only
	float m_lastDeviceFrame[2] = {};
	bool m_wasDevicePaused = false;

	// order of declaration is order of creation, members are destroyed in reverse
	SteamAudioRenderClock m_clock;
	Context m_context;
	Mixer m_mixer;
	std::unique_ptr<SteamAudioSimulation> m_simulation;
	std::unique_ptr<AudioPathfinder> m_pathfinder;
	std::unique_ptr<SteamAudioBus> m_masterBus;
	std::unique_ptr<SteamAudioReverbNode> m_reverbNode;
	std::unique_ptr<Device> m_device;

	SteamAudioVoiceContext m_voiceContext;
	bool m_hasSoundDevice = false;

	AudioPose m_listenerPose;
	DirectX::XMFLOAT3 m_previousListenerPosition{};
	bool m_hasPreviousListenerPosition = false;
	DirectX::XMFLOAT3 m_listenerVelocity{};

	// kept in order of creation
	std::vector<SteamAudioSource*> m_sources;
	std::vector<SteamAudioBus*> m_buses;
	std::vector<SteamAudioGeometry*> m_geometry;
	std::vector<SteamAudioReverbVolume*> m_reverbVolumes;
	std::vector<std::unique_ptr<AudioSource>> m_oneShots;

	float m_activeReverbOverrideWeight = 0.0f;
	float m_lastReverbDecayTime = 1.5f;
	float m_lastReverbDamping = 0.5f;

	std::atomic<float> m_audioThreadMs = 0.0f;
	std::atomic<float> m_audioThreadPeakMs = 0.0f;
	float m_pathfinderMs = 0.0f;
};
