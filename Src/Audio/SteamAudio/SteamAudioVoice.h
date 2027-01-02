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
	bool isVirtualized = false;
	bool useCheapSpatial = false;
	IPLVector3 direction = { 0.0f, 0.0f, -1.0f }; // in space of the listener
	float distanceGain = 1.0f;
	float directivityGain = 1.0f;
	float occlusion = 1.0f;
	float transmission[3] = { 1.0f, 1.0f, 1.0f };
	float airAbsorption[3] = { 1.0f, 1.0f, 1.0f };
	float doppler = 1.0f;
	float reflectionsGain = 0.0f; // zero unless this source is one of the reflecting ones
	bool isReflectionsPending = false; // the source has no current reflections, but some are on their way
	unsigned int restart = 0; // set by SteamAudioVoice::SetParameters, the play they belong to
	float reflectionsLevel = 1.0f; // gain of the reflections which come out, also of those already ringing
	IPLReflectionEffectIR reflectionsIr = nullptr;
	IPLCoordinateSpace3 listener = {};
	float pathGain = 0.0f; // of the sound coming around walls, added to the direct one
	float pathBands[3] = { 1.0f, 1.0f, 1.0f }; // relative to pathGain
	IPLVector3 pathDirection = { 0.0f, 0.0f, -1.0f };
	float reverbSendGain = 0.0f;
};

// audio side of a source: reads its clip, places it in space and applies its effects
class SteamAudioVoice : public SteamAudioNode
{
public:
	SteamAudioVoice(const SteamAudioVoiceContext& context, std::shared_ptr<SteamAudioClip> clip, bool isLooping, bool isSpatial, bool hasReflections, bool hasOcclusion, bool hasTransmission, bool hasAirAbsorption, bool hasPaths);
	virtual ~SteamAudioVoice() override;

public: // game thread
	void Play();
	void Pause();
	void Stop();
	bool IsPlaying() const;

	double GetPosition() const; // in seconds, see AudioSource
	void SetPosition(double seconds);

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
	virtual void ProcessMultiOutput(const float* input, float** outputs, unsigned int outputBusCount, unsigned int frameCount) noexcept override;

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
	// goes to m_start
	void Rewind() noexcept;
	void ResetProcessing() noexcept;

	// what is heard now, for GetPosition
	void PublishPosition() noexcept;

	// reads at the given pitch into m_frames, channels of the clip. Sets m_isEnded at the end
	void ReadClip(unsigned int frameCount, float ratioStart, float ratioEnd) noexcept;
	void AdvanceClip(unsigned int frameCount, float ratio) noexcept;
	// returns false if nothing could be added to the window
	bool FillWindow() noexcept;
	unsigned int ReadSource(float* output, unsigned int frameCount, bool& isEnd) noexcept;

	void Spatialize(const SteamAudioVoiceParameters& parameters, float* output, float* reverbOutput, unsigned int frameCount, bool isAudible) noexcept;
	void AddPath(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, AudioOutputMode outputMode, bool isStarting, bool isSwitching) noexcept;
	void AddReflections(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, AudioOutputMode outputMode, bool isSwitching) noexcept;

	// keeps m_mono for reflections which are not there yet, and notices when they arrive
	void UpdateHistory(const SteamAudioVoiceParameters& parameters, bool isFed) noexcept;

	// effects of a spatial source, on m_mono
	void ApplyEffects(unsigned int frameCount) noexcept;

	// mixes m_fadePlanar, the output of the heard mode, into m_planar, the output of the wanted one
	// it is a fade to the wanted mode when switching, otherwise only the heard mode stays
	void BlendModes(unsigned int frameCount, bool isSwitching) noexcept;

private:
	const SteamAudioVoiceContext m_context;
	const std::shared_ptr<SteamAudioClip> m_clip;
	const bool m_isSpatial;
	const bool m_hasReflections;
	const bool m_hasOcclusion;
	const bool m_hasTransmission;
	const bool m_hasAirAbsorption;
	const bool m_hasPaths;

	SteamAudioEffectChain m_effects;

	// as set by the game thread, which gives it back until the voice has played on from it. Used by the game thread only
	double m_setSeconds = 0.0;

	// written by the game thread
	std::atomic<bool> m_playRequested = false;
	std::atomic<unsigned int> m_restart = 1; // changes whenever playback has to start over
	std::atomic<unsigned int> m_stops = 0;
	std::atomic<double> m_startFrames = 0.0; // where m_restart starts, written before it
	std::atomic<VolumeCommand> m_volumeCommand = VolumeCommand{ 1.0f, 0.0f };
	std::atomic<unsigned int> m_volumeRevision = 0;
	std::atomic<float> m_pitch = 1.0f;
	std::atomic<bool> m_isLooping = false;
	SteamAudioTripleBuffer<SteamAudioVoiceParameters> m_parameters;

	// written by the audio thread
	std::atomic<unsigned int> m_ended = 0; // value of m_restart whose playback reached the end
	std::atomic<unsigned int> m_finished = 0; // the same, after all tails
	std::atomic<bool> m_isSounding = false;
	std::atomic<double> m_heardFrames = 0.0; // written before m_positionRestart
	std::atomic<unsigned int> m_positionRestart = 0; // the value of m_restart which m_heardFrames belongs to

private: // used by the audio thread only
	// clip
	bool m_isStreamInitialized = false;
	ma_resource_manager_data_source m_stream = {};
	bool m_isStreamLooping = false;
	ma_uint64 m_cursor = 0; // for decoded clips
	bool m_isAtStart = true; // nothing was read since the last rewind
	double m_start = 0.0; // frame of the clip which was rewound to
	bool m_hasRun = false; // a block was processed with parameters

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
	unsigned int m_currentStops = 0;
	unsigned int m_currentVolumeRevision = 0;
	float m_volume = 1.0f;
	float m_volumeTarget = 1.0f;
	float m_volumeFramesLeft = 0.0f;
	float m_appliedGain = 0.0f;
	float m_virtualGain = 1.0f;
	long long m_tail = 0; // frames which still have to be processed after the input

	// spatialization
	IPLDirectEffect m_directEffect = nullptr;
	IPLBinauralEffect m_binauralEffect = nullptr;
	IPLPanningEffect m_panningEffect = nullptr;
	IPLReflectionEffect m_reflectionEffect = nullptr;
	IPLAmbisonicsDecodeEffect m_decodeEffects[2] = {}; // one for each output mode, since they hold state

	// a second direction for the way around walls, with its own filter
	IPLDirectEffect m_pathFilter = nullptr;
	IPLBinauralEffect m_pathBinauralEffect = nullptr;
	IPLPanningEffect m_pathPanningEffect = nullptr;
	std::vector<float> m_pathInput;
	std::vector<float> m_pathFiltered;
	float m_pathGain = 0.0f; // applied at the end of the last block
	bool m_isPathActive = false; // the effects hold sound

	std::vector<float> m_mono;
	std::vector<float> m_effectSamples; // m_mono on two channels, which effects work on
	std::vector<float> m_direct;
	std::vector<float> m_reflectionsInput;
	std::vector<float> m_ambisonics;
	std::vector<float> m_planar; // two channels
	std::vector<float> m_fadePlanar; // the same, for the heard mode while another one is wanted

	// input from before the first reflections, a ring of blocks. They go through the effect when those arrive,
	// so the tail is in time and only what was due before that is missing. The voice stays alive while it holds any
	std::vector<float> m_history;
	unsigned int m_historyStart = 0;
	unsigned int m_historyCount = 0;
	unsigned int m_maxWaitBlocks = 0;
	unsigned int m_waitBlocks = 0; // left until waiting is given up, after the input has ended

	float m_reflectionsSend = 0.0f;
	float m_reflectionsLevel = -1.0f; // negative: nothing was heard yet
	float m_reverbSendGain = -1.0f; // negative: not processed yet
	unsigned int m_reflectionTailFrames = 0;
	bool m_isReflecting = false; // the reflection effect holds sound
	bool m_areEffectsReset = true;
	float m_lastDistanceGain = 0.0f;
	bool m_isWarmingUp = false; // the effects of the wanted mode have run unheard for a block
	AudioOutputMode m_lastOutputMode = AudioOutputMode::Headphones;
};
