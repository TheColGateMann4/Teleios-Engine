#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioTypes.h"
#include "Audio/SteamAudio/SteamAudioDsp.h"
#include "Audio/SteamAudio/SteamAudioNode.h"
#include "Audio/SteamAudio/SteamAudioSimulation.h"

#include <phonon.h>

class SteamAudioClip;

// internal to the Steam Audio backend

// hands the newest value from one writing thread to one reading thread without locks
template<class Type>
class SteamAudioTripleBuffer
{
public:
	void Write(const Type& value)
	{
		m_slots[m_writeIndex] = value;
		m_writeIndex = m_middle.exchange(m_writeIndex | newFlag) & indexMask;
	}

	const Type& Read() noexcept
	{
		if (m_middle.load() & newFlag)
			m_readIndex = m_middle.exchange(m_readIndex) & indexMask;

		return m_slots[m_readIndex];
	}

private:
	static constexpr unsigned int newFlag = 4;
	static constexpr unsigned int indexMask = 3;

	Type m_slots[3] = {};
	std::atomic<unsigned int> m_middle = 1;
	unsigned int m_writeIndex = 0;
	unsigned int m_readIndex = 2;
};

// objects of the system which every voice needs
struct SteamAudioVoiceContext
{
	ma_node_graph* pGraph = nullptr;
	ma_resource_manager* pResourceManager = nullptr;
	bool isOffline = false;
	IPLContext context = nullptr;
	IPLHRTF hrtf = nullptr;
	IPLAudioSettings audioSettings = {};
	int reflectionIrSize = 0;
	const std::atomic<AudioOutputMode>* pOutputMode = nullptr;
	const SteamAudioRenderClock* pClock = nullptr;
};

// results of the game thread, published once per update
struct SteamAudioVoiceParameters
{
	bool isReady = false; // nothing plays before the first update which knows the source
	IPLVector3 direction = { 0.0f, 0.0f, -1.0f }; // in space of the listener
	float distanceGain = 1.0f;
	float directivityGain = 1.0f;
	float occlusion = 1.0f;
	float transmission[3] = { 1.0f, 1.0f, 1.0f };
	float airAbsorption[3] = { 1.0f, 1.0f, 1.0f };
	float doppler = 1.0f;
	float reflectionsGain = 0.0f; // zero unless this source is one of the reflecting ones
	IPLReflectionEffectIR reflectionsIr = nullptr;
	IPLCoordinateSpace3 listener = {};
};

// audio side of a source: reads its clip, places it in space and applies its effects
class SteamAudioVoice : public SteamAudioNode
{
public:
	SteamAudioVoice(const SteamAudioVoiceContext& context, std::shared_ptr<SteamAudioClip> clip, bool isLooping, bool isSpatial, bool hasReflections, bool hasOcclusion, bool hasTransmission, bool hasAirAbsorption);
	virtual ~SteamAudioVoice() override;

public: // game thread
	void Play();
	void Pause();
	void Stop();
	bool IsPlaying() const;

	// true when an ended sound and all of its tails are over
	bool IsFinished() const;

	// false once nothing can be heard of it
	bool IsSounding() const;

	void FadeTo(float volume, float seconds);
	void SetPitch(float pitch);
	void SetLooping(bool looping);

	void SetParameters(const SteamAudioVoiceParameters& parameters);

	SteamAudioEffectChain& GetEffects();

protected:
	virtual void Process(const float* input, float* output, unsigned int frameCount) noexcept override;

private:
	struct VolumeCommand
	{
		float volume;
		float seconds;
	};

private:
	void Release() noexcept;
	void CreateEffects();

	void UpdateVolume(unsigned int frameCount) noexcept;
	void Rewind() noexcept;
	void ResetProcessing() noexcept;

	// reads at the given pitch into m_frames, channels of the clip. Sets m_isEnded at the end
	void ReadClip(unsigned int frameCount, float ratioStart, float ratioEnd) noexcept;
	// returns false if nothing could be added to the window
	bool FillWindow() noexcept;
	unsigned int ReadSource(float* output, unsigned int frameCount, bool& isEnd) noexcept;

	void Spatialize(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, bool isAudible) noexcept;
	void AddReflections(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount) noexcept;

private:
	const SteamAudioVoiceContext m_context;
	const std::shared_ptr<SteamAudioClip> m_clip;
	const bool m_isSpatial;
	const bool m_hasReflections;
	const bool m_hasOcclusion;
	const bool m_hasTransmission;
	const bool m_hasAirAbsorption;

	SteamAudioEffectChain m_effects;

	// written by the game thread
	std::atomic<bool> m_playRequested = false;
	std::atomic<unsigned int> m_restart = 1; // changes whenever playback has to start over
	std::atomic<VolumeCommand> m_volumeCommand = VolumeCommand{ 1.0f, 0.0f };
	std::atomic<unsigned int> m_volumeRevision = 0;
	std::atomic<float> m_pitch = 1.0f;
	std::atomic<bool> m_isLooping = false;
	SteamAudioTripleBuffer<SteamAudioVoiceParameters> m_parameters;

	// written by the audio thread
	std::atomic<unsigned int> m_ended = 0; // value of m_restart whose playback reached the end
	std::atomic<unsigned int> m_finished = 0; // the same, after all tails
	std::atomic<bool> m_isSounding = false;

private: // used by the audio thread only
	// clip
	bool m_isStreamInitialized = false;
	ma_resource_manager_data_source m_stream = {};
	bool m_isStreamLooping = false;
	ma_uint64 m_cursor = 0; // for decoded clips
	bool m_isAtStart = true;

	std::vector<float> m_window; // input of the pitch interpolation, one old frame stays in front
	unsigned int m_windowFrames = 1;
	double m_position = 1.0;
	int m_endFrame = -1; // first frame of the window after the end of the clip
	bool m_isEnded = false;
	float m_ratio = 0.0f;

	bool m_hasChannelConverter = false;
	ma_channel_converter m_channelConverter = {};
	std::vector<float> m_frames; // channels of the clip

	// playback
	unsigned int m_currentRestart = 1;
	unsigned int m_currentVolumeRevision = 0;
	float m_volume = 1.0f;
	float m_volumeTarget = 1.0f;
	float m_volumeFramesLeft = 0.0f;
	float m_appliedGain = 0.0f;
	long long m_tail = 0; // frames which still have to be processed after the input

	// spatialization
	IPLDirectEffect m_directEffect = nullptr;
	IPLBinauralEffect m_binauralEffect = nullptr;
	IPLPanningEffect m_panningEffect = nullptr;
	IPLReflectionEffect m_reflectionEffect = nullptr;
	IPLAmbisonicsDecodeEffect m_decodeEffect = nullptr;

	std::vector<float> m_mono;
	std::vector<float> m_direct;
	std::vector<float> m_reflectionsInput;
	std::vector<float> m_ambisonics;
	std::vector<float> m_planar; // two channels

	float m_reflectionsSend = 0.0f;
	bool m_isReflecting = false; // the reflection effect holds sound
	bool m_areEffectsReset = true;
	float m_lastDistanceGain = 0.0f;
	AudioOutputMode m_lastOutputMode = AudioOutputMode::Headphones;
};
