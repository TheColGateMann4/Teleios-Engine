#include "SteamAudioVoice.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr unsigned int windowCapacity = 2048;
	constexpr unsigned int stopRampFrames = 128;

	// positions in a clip are multiples of this, which doubles add and turn into seconds and back without rounding
	constexpr double positionSteps = 65536.0;

	double Quantize(double frames) noexcept
	{
		return std::round(frames * positionSteps) / positionSteps;
	}

	constexpr float reflectionsWaitTime = 0.5f; // longest wait for the first reflections after the input ended
	constexpr unsigned int historyMarginBlocks = 8; // so a short sound is still whole at the end of the wait
	constexpr float reflectionsLevelTime = 0.15f; // a change from silent to full takes this long, so a pillar does not click

	// the decoder for speakers is this much louder against panned direct sound than the one for headphones against HRTF
	constexpr float speakerReflectionsGain = 0.316f; // -10 dB

	// Catmull-Rom, returns the second sample exactly at fraction 0
	float Interpolate(float previous, float current, float next, float after, float fraction) noexcept
	{
		const float a = -0.5f * previous + 1.5f * current - 1.5f * next + 0.5f * after;
		const float b = previous - 2.5f * current + 2.0f * next - 0.5f * after;
		const float c = -0.5f * previous + 0.5f * next;

		return ((a * fraction + b) * fraction + c) * fraction + current;
	}

	// offline there is no job thread, so streamed data is loaded right here
	void ProcessJobs(ma_resource_manager* pResourceManager) noexcept
	{
		while (ma_resource_manager_process_next_job(pResourceManager) == MA_SUCCESS) {}
	}
}

SteamAudioVoice::SteamAudioVoice(const SteamAudioVoiceContext& context, std::shared_ptr<SteamAudioClip> clip, bool isLooping, bool isSpatial, bool hasReflections, bool hasOcclusion, bool hasTransmission, bool hasAirAbsorption, bool hasPaths)
	:
	m_context(context),
	m_clip(std::move(clip)),
	m_isSpatial(isSpatial),
	m_hasReflections(isSpatial && hasReflections),
	m_hasOcclusion(hasOcclusion),
	m_hasTransmission(hasOcclusion && hasTransmission),
	m_hasAirAbsorption(hasAirAbsorption),
	m_hasPaths(isSpatial && hasPaths),
	m_effects(*context.pClock, static_cast<unsigned int>(context.audioSettings.samplingRate), static_cast<unsigned int>(context.audioSettings.frameSize))
{
	const size_t frameSize = static_cast<size_t>(m_context.audioSettings.frameSize);
	const unsigned int channelCount = m_clip->GetChannelCount();

	m_isLooping = isLooping;
	m_window.resize(static_cast<size_t>(windowCapacity) * channelCount, 0.0f);
	m_frames.resize(frameSize * channelCount);

	try
	{
		if (channelCount > 2)
		{
			const ma_channel_converter_config config = ma_channel_converter_config_init(ma_format_f32, channelCount, nullptr, 2, nullptr, ma_channel_mix_mode_default);
			THROW_INTERNAL_ERROR_IF("Failed to create audio channel converter", ma_channel_converter_init(&config, nullptr, &m_channelConverter) != MA_SUCCESS);

			m_hasChannelConverter = true;
		}

		if (m_clip->IsStreamed())
		{
			// looping has to be known before the first pages are decoded
			const ma_uint32 flags = MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_STREAM | (isLooping ? MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_LOOPING : 0u);
			THROW_INTERNAL_ERROR_IF(("Failed to stream audio file: " + m_clip->GetPath()).c_str(),
				ma_resource_manager_data_source_init(m_context.pResourceManager, m_clip->GetStreamName().c_str(), flags, nullptr, &m_stream) != MA_SUCCESS);

			m_isStreamInitialized = true;
			m_isStreamLooping = isLooping;

			if (m_context.isOffline)
				ProcessJobs(m_context.pResourceManager);
		}

		if (m_isSpatial)
			CreateEffects();

		Initialize(*m_context.pGraph, false, m_isSpatial ? 2u : 1u);
	}
	catch (...)
	{
		Release();
		throw;
	}
}

SteamAudioVoice::~SteamAudioVoice()
{
	Disconnect();
	m_context.pClock->Wait();
	Release();
}

void SteamAudioVoice::CreateEffects()
{
	const size_t frameSize = static_cast<size_t>(m_context.audioSettings.frameSize);
	IPLAudioSettings audioSettings = m_context.audioSettings;

	m_mono.resize(frameSize);
	m_effectSamples.resize(frameSize * 2);
	m_direct.resize(frameSize);
	m_planar.resize(frameSize * 2);
	m_fadePlanar.resize(frameSize * 2);

	IPLDirectEffectSettings directSettings = { 1 };
	SteamAudioConversions::CheckStatus(iplDirectEffectCreate(m_context.context, &audioSettings, &directSettings, &m_directEffect), "Failed to create audio direct effect");

	IPLBinauralEffectSettings binauralSettings = { m_context.hrtf };
	SteamAudioConversions::CheckStatus(iplBinauralEffectCreate(m_context.context, &audioSettings, &binauralSettings, &m_binauralEffect), "Failed to create audio binaural effect");

	IPLSpeakerLayout stereo = {};
	stereo.type = IPL_SPEAKERLAYOUTTYPE_STEREO;

	IPLPanningEffectSettings panningSettings = { stereo };
	SteamAudioConversions::CheckStatus(iplPanningEffectCreate(m_context.context, &audioSettings, &panningSettings, &m_panningEffect), "Failed to create audio panning effect");

	if (m_hasPaths)
	{
		m_pathInput.resize(frameSize);
		m_pathFiltered.resize(frameSize);

		SteamAudioConversions::CheckStatus(iplDirectEffectCreate(m_context.context, &audioSettings, &directSettings, &m_pathFilter), "Failed to create audio path filter");
		SteamAudioConversions::CheckStatus(iplBinauralEffectCreate(m_context.context, &audioSettings, &binauralSettings, &m_pathBinauralEffect), "Failed to create audio binaural effect");
		SteamAudioConversions::CheckStatus(iplPanningEffectCreate(m_context.context, &audioSettings, &panningSettings, &m_pathPanningEffect), "Failed to create audio panning effect");
	}

	if (!m_hasReflections)
		return;

	m_maxWaitBlocks = static_cast<unsigned int>(std::ceil(reflectionsWaitTime * static_cast<float>(audioSettings.samplingRate) / static_cast<float>(audioSettings.frameSize)));
	m_history.resize(frameSize * (m_maxWaitBlocks + historyMarginBlocks));
	m_reflectionsInput.resize(frameSize);
	m_ambisonics.resize(frameSize * SteamAudioSimulation::reflectionsChannelCount);

	IPLReflectionEffectSettings reflectionSettings = {};
	reflectionSettings.type = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
	reflectionSettings.irSize = m_context.reflectionIrSize;
	reflectionSettings.numChannels = SteamAudioSimulation::reflectionsChannelCount;
	SteamAudioConversions::CheckStatus(iplReflectionEffectCreate(m_context.context, &audioSettings, &reflectionSettings, &m_reflectionEffect), "Failed to create audio reflection effect");

	IPLAmbisonicsDecodeEffectSettings decodeSettings = {};
	decodeSettings.speakerLayout = stereo;
	decodeSettings.hrtf = m_context.hrtf;
	decodeSettings.maxOrder = SteamAudioSimulation::reflectionsOrder;

	for (IPLAmbisonicsDecodeEffect& decodeEffect : m_decodeEffects)
		SteamAudioConversions::CheckStatus(iplAmbisonicsDecodeEffectCreate(m_context.context, &audioSettings, &decodeSettings, &decodeEffect), "Failed to create audio ambisonics effect");
}

void SteamAudioVoice::Release() noexcept
{
	if (m_isStreamInitialized)
		ma_resource_manager_data_source_uninit(&m_stream);

	if (m_hasChannelConverter)
		ma_channel_converter_uninit(&m_channelConverter, nullptr);

	// release functions ignore null handles
	iplDirectEffectRelease(&m_directEffect);
	iplBinauralEffectRelease(&m_binauralEffect);
	iplPanningEffectRelease(&m_panningEffect);
	iplDirectEffectRelease(&m_pathFilter);
	iplBinauralEffectRelease(&m_pathBinauralEffect);
	iplPanningEffectRelease(&m_pathPanningEffect);
	iplReflectionEffectRelease(&m_reflectionEffect);

	for (IPLAmbisonicsDecodeEffect& decodeEffect : m_decodeEffects)
		iplAmbisonicsDecodeEffectRelease(&decodeEffect);
}

void SteamAudioVoice::Play()
{
	// also one which was set to the end and has not played on from there
	const double length = static_cast<double>(m_clip->GetDataLength()) / m_clip->GetDataSampleRate();

	if (m_ended == m_restart || (!m_isLooping && m_positionRestart != m_restart && m_setSeconds >= length))
	{
		m_setSeconds = 0.0;
		m_startFrames = 0.0;
		m_restart++;
	}

	m_playRequested = true;
}

void SteamAudioVoice::Pause()
{
	m_playRequested = false;
}

void SteamAudioVoice::Stop()
{
	m_playRequested = false;
	m_setSeconds = 0.0;
	m_startFrames = 0.0;
	m_stops++; // before the restart, so both are seen together
	m_restart++;
}

bool SteamAudioVoice::IsPlaying() const
{
	return m_playRequested && m_ended != m_restart;
}

double SteamAudioVoice::GetPosition() const
{
	if (m_positionRestart != m_restart)
		return m_setSeconds;

	return m_heardFrames / m_clip->GetDataSampleRate();
}

void SteamAudioVoice::SetPosition(double seconds)
{
	const double rate = m_clip->GetDataSampleRate();
	const double length = static_cast<double>(m_clip->GetDataLength()) / rate;

	if (seconds > length)
		seconds = m_isLooping ? std::fmod(seconds, length) : length;

	// it would otherwise start to play again
	if (m_ended == m_restart)
		m_playRequested = false;

	m_setSeconds = seconds;
	m_startFrames = Quantize(seconds * rate);
	m_restart++;
}

bool SteamAudioVoice::IsFinished() const
{
	return m_finished == m_restart;
}

bool SteamAudioVoice::IsSounding() const
{
	return IsPlaying() || m_isSounding;
}

void SteamAudioVoice::FadeTo(float volume, float seconds)
{
	m_volumeCommand = VolumeCommand{ volume, seconds };
	m_volumeRevision++;
}

void SteamAudioVoice::SetPitch(float pitch)
{
	m_pitch = pitch;
}

void SteamAudioVoice::SetLooping(bool looping)
{
	m_isLooping = looping;
}

void SteamAudioVoice::SetParameters(const SteamAudioVoiceParameters& parameters)
{
	SteamAudioVoiceParameters published = parameters;
	published.restart = m_restart;

	m_parameters.Write(published);
}

SteamAudioEffectChain& SteamAudioVoice::GetEffects()
{
	return m_effects;
}

void SteamAudioVoice::Process(const float* input, float* output, unsigned int frameCount) noexcept
{
	float* outputs[] = { output };
	ProcessMultiOutput(input, outputs, 1, frameCount);
}

void SteamAudioVoice::ProcessMultiOutput(const float* input, float** outputs, unsigned int outputBusCount, unsigned int frameCount) noexcept
{
	float* output = outputs[0];
	float* reverbOutput = outputBusCount >= 2 ? outputs[1] : nullptr;

	std::fill(output, output + static_cast<size_t>(frameCount) * 2, 0.0f);

	if (reverbOutput != nullptr)
		std::fill(reverbOutput, reverbOutput + static_cast<size_t>(frameCount) * 2, 0.0f);

	// the graph is created with blocks of the frame size, which Steam Audio depends on
	if (frameCount != static_cast<unsigned int>(m_context.audioSettings.frameSize))
		return;

	const SteamAudioVoiceParameters& parameters = m_parameters.Read();

	const bool playRequested = m_playRequested;
	const unsigned int restart = m_restart;
	const unsigned int stops = m_stops;
	const double start = m_startFrames; // after m_restart, a newer one is rewound to again in the next block
	bool isRestarting = restart != m_currentRestart;

	// pages of a stream which has not started yet are decoded again when looping changes
	if (m_isStreamInitialized && m_isAtStart && m_isLooping != m_isStreamLooping)
		Rewind();

	// an ended sound which is played again keeps what still rings of it, only Stop cuts that
	if (isRestarting && m_isEnded && stops == m_currentStops && (m_tail > 0 || m_historyCount > 0))
	{
		m_start = start;
		Rewind();
		m_currentRestart = restart;
		isRestarting = false;
	}

	// a sound which is heard fades out over this block before it starts over
	if (isRestarting && ((m_appliedGain <= 0.0f && m_tail <= 0) || m_virtualGain <= 0.0f))
	{
		ResetProcessing();
		m_start = start;
		Rewind();
		m_currentRestart = restart;
		m_currentStops = stops;
		isRestarting = false;
		m_virtualGain = parameters.isVirtualized ? 0.0f : 1.0f;
	}

	const bool isPlaying = playRequested && !isRestarting && m_ended != m_currentRestart && parameters.isReady;
	const bool hasRun = m_hasRun;
	m_hasRun = m_hasRun || parameters.isReady;

	UpdateVolume(frameCount);

	if (!isPlaying && !isRestarting && m_appliedGain <= 0.0f && m_tail <= 0 && m_historyCount == 0)
	{
		m_isSounding = false;
		m_virtualGain = parameters.isVirtualized ? 0.0f : 1.0f;
		return;
	}

	if (m_appliedGain <= 0.0f && m_tail <= 0 && m_historyCount == 0 && parameters.isVirtualized)
		m_virtualGain = 0.0f;

	if (parameters.isVirtualized && m_virtualGain <= 0.0f)
	{
		ResetProcessing();

		if (isPlaying && !m_isEnded)
		{
			const float rate = static_cast<float>(m_clip->GetDataSampleRate()) / static_cast<float>(m_context.audioSettings.samplingRate);
			const float ratio = std::clamp(m_pitch * parameters.doppler * rate, 1.0f / 16.0f, 16.0f);

			AdvanceClip(frameCount, ratio);
			PublishPosition();
			m_ratio = ratio;
		}

		if (m_isEnded)
		{
			m_ended = m_currentRestart;
			m_finished = m_currentRestart;
		}

		m_isSounding = false;
		return;
	}

	// input
	const bool isFeeding = !m_isEnded && (isPlaying || m_appliedGain > 0.0f);
	bool isFed = false;

	float gainStart = 0.0f;
	float gainEnd = 0.0f;

	if (isFeeding)
	{
		// a sound starting from its beginning keeps its attack, a resumed one is faded in. A new source which was set
		// into its clip goes on as one which was never interrupted
		if (isPlaying && m_isAtStart && (m_start <= 0.0 || !hasRun))
			m_appliedGain = m_volume;

		gainStart = m_appliedGain;
		gainEnd = isPlaying ? m_volume : 0.0f;

		const float rate = static_cast<float>(m_clip->GetDataSampleRate()) / static_cast<float>(m_context.audioSettings.samplingRate);
		const float ratio = std::clamp(m_pitch * parameters.doppler * rate, 1.0f / 16.0f, 16.0f);

		if (m_ratio == 0.0f)
			m_ratio = ratio;

		ReadClip(frameCount, m_ratio, ratio);
		PublishPosition();
		m_ratio = ratio;

		isFed = true;
	}

	m_appliedGain = m_isEnded ? 0.0f : gainEnd;

	// a stream which is still decoded after a seek starts mid sound once it is there, which has to be faded in
	if (m_start > 0.0 && m_isAtStart)
		m_appliedGain = 0.0f;

	if (m_isEnded)
	{
		// before the end, since an Update in between would take the voice for silent and not wait for its reflections
		m_isSounding = true;
		m_ended = m_currentRestart;
	}

	const unsigned int channelCount = m_clip->GetChannelCount();
	const float gainStep = (gainEnd - gainStart) / static_cast<float>(frameCount);

	if (isFed)
	{
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = gainStart + gainStep * static_cast<float>(frame + 1);

			for (unsigned int channel = 0; channel < channelCount; channel++)
				m_frames[static_cast<size_t>(frame) * channelCount + channel] *= gain;
		}
	}
	else
		std::fill(m_frames.begin(), m_frames.end(), 0.0f);

	const bool isAudible = !m_isSpatial || parameters.distanceGain > 0.0f || m_lastDistanceGain > 0.0f || m_isReflecting || parameters.reflectionsGain > 0.0f || m_historyCount > 0
		|| parameters.pathGain > 0.0f || m_isPathActive;

	// tail
	{
		long long tail = m_tail - frameCount;

		// also when nothing is heard: effects keep what they got, which is heard once the source can be again
		if (isFed)
		{
			long long fedTail = m_effects.GetTailFrames();

			if (m_isSpatial)
				fedTail += 2 * static_cast<long long>(frameCount);

			if (m_reflectionsSend > 0.0f || parameters.reflectionsGain > 0.0f)
				fedTail += m_context.reflectionIrSize;

			tail = std::max(tail, fedTail);
		}

		m_tail = std::max(tail, 0ll);
	}

	if (m_isSpatial)
	{
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			float sum = 0.0f;

			for (unsigned int channel = 0; channel < channelCount; channel++)
				sum += m_frames[static_cast<size_t>(frame) * channelCount + channel];

			m_mono[frame] = sum / static_cast<float>(channelCount);
		}

		// before the source is placed in space, so tails of effects have its position and everything which blocks it
		ApplyEffects(frameCount);

		if (m_reflectionEffect != nullptr)
			UpdateHistory(parameters, isFed);

		Spatialize(parameters, output, reverbOutput, frameCount, isAudible);
	}
	else if (channelCount == 1)
	{
		for (unsigned int frame = 0; frame < frameCount; frame++)
			output[frame * 2] = output[frame * 2 + 1] = m_frames[frame];
	}
	else if (channelCount == 2)
		std::copy(m_frames.begin(), m_frames.end(), output);
	else
		ma_channel_converter_process_pcm_frames(&m_channelConverter, output, m_frames.data(), frameCount);

	if (!m_isSpatial)
		m_effects.Process(output, frameCount);

	if (parameters.isVirtualized || m_virtualGain < 1.0f)
	{
		const float virtualStart = m_virtualGain;
		const float virtualEnd = parameters.isVirtualized ? 0.0f : 1.0f;
		const float virtualStep = (virtualEnd - virtualStart) / static_cast<float>(frameCount);

		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = virtualStart + virtualStep * static_cast<float>(frame + 1);

			output[frame * 2] *= gain;
			output[frame * 2 + 1] *= gain;

			if (reverbOutput != nullptr)
			{
				reverbOutput[frame * 2] *= gain;
				reverbOutput[frame * 2 + 1] *= gain;
			}
		}

		m_virtualGain = virtualEnd;
	}

	if (isRestarting)
	{
		// old sound ends here, including its tails
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = frame < stopRampFrames ? 1.0f - static_cast<float>(frame + 1) / static_cast<float>(stopRampFrames) : 0.0f;

			output[frame * 2] *= gain;
			output[frame * 2 + 1] *= gain;

			if (reverbOutput != nullptr)
			{
				reverbOutput[frame * 2] *= gain;
				reverbOutput[frame * 2 + 1] *= gain;
			}
		}

		ResetProcessing();
		m_start = start;
		Rewind();
		m_currentRestart = restart;
		m_currentStops = stops;
		m_isSounding = false;
		m_virtualGain = parameters.isVirtualized ? 0.0f : 1.0f;

		return;
	}

	const bool isOver = (!isPlaying || m_isEnded) && m_tail <= 0 && m_appliedGain <= 0.0f && m_historyCount == 0;

	if (isOver)
	{
		ResetProcessing();
		m_virtualGain = parameters.isVirtualized ? 0.0f : 1.0f;

		if (m_isEnded)
			m_finished = m_currentRestart;
	}

	m_isSounding = !isOver;
}

void SteamAudioVoice::UpdateVolume(unsigned int frameCount) noexcept
{
	const unsigned int revision = m_volumeRevision;

	if (revision != m_currentVolumeRevision)
	{
		const VolumeCommand command = m_volumeCommand;
		m_currentVolumeRevision = revision;
		m_volumeTarget = command.volume;

		// without a fade a change is still spread over one block, unless nothing is heard
		if (command.seconds <= 0.0f && m_appliedGain <= 0.0f)
			m_volume = command.volume;

		m_volumeFramesLeft = std::max(command.seconds * static_cast<float>(m_context.audioSettings.samplingRate), static_cast<float>(frameCount));
	}

	if (m_volumeFramesLeft > static_cast<float>(frameCount))
	{
		m_volume += (m_volumeTarget - m_volume) * static_cast<float>(frameCount) / m_volumeFramesLeft;
		m_volumeFramesLeft -= static_cast<float>(frameCount);
	}
	else
	{
		m_volume = m_volumeTarget;
		m_volumeFramesLeft = 0.0f;
	}
}

void SteamAudioVoice::Rewind() noexcept
{
	const bool isLooping = m_isLooping;
	const bool isLoopingChanged = m_isStreamInitialized && isLooping != m_isStreamLooping;
	const ma_uint64 length = m_clip->GetDataLength();

	// looping can have been turned on since the position was set
	double start = std::min(m_start, static_cast<double>(length));

	if (isLooping && start >= static_cast<double>(length))
		start = 0.0;

	const ma_uint64 frame = static_cast<ma_uint64>(start);

	// the interpolation needs the frame before, which is read first. At the start of the clip it is silence
	const bool hasPrevious = frame > 0 || (isLooping && start > 0.0);
	const ma_uint64 cursor = !hasPrevious ? 0 : frame > 0 ? frame - 1 : length - 1;

	// pages are decoded with the looping of that moment, so it has to be set before the seek
	if (isLoopingChanged)
	{
		ma_data_source_set_looping(&m_stream, isLooping);
		m_isStreamLooping = isLooping;

		// seeking to the current position does nothing, moving away first makes the pages be decoded again
		ma_data_source_seek_to_pcm_frame(&m_stream, cursor + 1);
	}

	if (m_isStreamInitialized)
	{
		// does nothing for a stream which is there already, such as one which has not been read
		ma_data_source_seek_to_pcm_frame(&m_stream, cursor);

		if (m_context.isOffline)
			ProcessJobs(m_context.pResourceManager);
	}

	std::fill(m_window.begin(), m_window.end(), 0.0f);
	m_windowFrames = hasPrevious ? 0 : 1;
	m_position = 1.0 + (start - static_cast<double>(frame));
	m_endFrame = -1;
	m_cursor = cursor;
	m_ratio = 0.0f;
	m_isEnded = false;
	m_isAtStart = true;
}

void SteamAudioVoice::PublishPosition() noexcept
{
	// nothing is there yet, such as a stream which is still decoded after a seek
	if (m_isAtStart)
		return;

	const double length = static_cast<double>(m_clip->GetDataLength());
	double position = length;

	if (!m_isEnded)
	{
		ma_uint64 cursor = m_cursor;

		// the stream knows where it wraps, which can differ by a frame from what the file says
		if (m_isStreamInitialized && ma_data_source_get_cursor_in_pcm_frames(&m_stream, &cursor) != MA_SUCCESS)
			return;

		// without the look ahead of the window, which can reach back over the end of a loop
		position = static_cast<double>(cursor) - static_cast<double>(m_windowFrames) + m_position;

		if (m_isLooping)
		{
			position = std::fmod(position, length);

			if (position < 0.0)
				position += length;
		}
		else
			position = std::clamp(position, 0.0, length);
	}

	m_heardFrames = position;
	m_positionRestart = m_currentRestart;
}

void SteamAudioVoice::ResetProcessing() noexcept
{
	m_isWarmingUp = false;
	m_appliedGain = 0.0f;
	m_tail = 0;
	m_historyCount = 0;
	m_waitBlocks = 0;
	m_reflectionsSend = 0.0f;
	m_reflectionsLevel = -1.0f;
	m_reverbSendGain = -1.0f;
	m_reflectionTailFrames = 0;
	m_isReflecting = false;
	m_lastDistanceGain = 0.0f;
	m_pathGain = 0.0f;

	m_effects.Reset();

	if (m_areEffectsReset)
		return;

	iplDirectEffectReset(m_directEffect);
	iplBinauralEffectReset(m_binauralEffect);
	iplPanningEffectReset(m_panningEffect);

	if (m_hasPaths)
	{
		iplDirectEffectReset(m_pathFilter);
		iplBinauralEffectReset(m_pathBinauralEffect);
		iplPanningEffectReset(m_pathPanningEffect);
		m_isPathActive = false;
	}

	if (m_reflectionEffect != nullptr)
	{
		iplReflectionEffectReset(m_reflectionEffect);

		for (IPLAmbisonicsDecodeEffect decodeEffect : m_decodeEffects)
			iplAmbisonicsDecodeEffectReset(decodeEffect);
	}

	m_areEffectsReset = true;
}

void SteamAudioVoice::ReadClip(unsigned int frameCount, float ratioStart, float ratioEnd) noexcept
{
	const unsigned int channelCount = m_clip->GetChannelCount();
	const float ratioStep = (ratioEnd - ratioStart) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		float* output = m_frames.data() + static_cast<size_t>(frame) * channelCount;

		unsigned int index = static_cast<unsigned int>(m_position);
		bool hasData = true;

		// the interpolation needs one frame before the position and two after it
		while (hasData && index + 2 >= m_windowFrames)
		{
			hasData = FillWindow();
			index = static_cast<unsigned int>(m_position);
		}

		if (m_endFrame >= 0 && static_cast<int>(index) >= m_endFrame)
			m_isEnded = true;

		// silence after the end, or while a stream is still loading
		if (m_isEnded || !hasData)
		{
			std::fill(output, m_frames.data() + static_cast<size_t>(frameCount) * channelCount, 0.0f);
			return;
		}

		const float fraction = static_cast<float>(m_position - index);
		const float* window = m_window.data() + static_cast<size_t>(index - 1) * channelCount;

		for (unsigned int channel = 0; channel < channelCount; channel++)
			output[channel] = Interpolate(window[channel], window[channelCount + channel], window[2 * channelCount + channel], window[3 * channelCount + channel], fraction);

		m_position += Quantize(ratioStart + ratioStep * static_cast<float>(frame + 1));
		m_isAtStart = false;
	}

	// a clip which ends exactly with the block has ended already
	if (m_endFrame >= 0 && static_cast<int>(m_position) >= m_endFrame)
		m_isEnded = true;
}

void SteamAudioVoice::AdvanceClip(unsigned int frameCount, float ratio) noexcept
{
	ma_uint64 frames = static_cast<ma_uint64>(std::llround(static_cast<double>(frameCount) * ratio));

	if (frames == 0)
		return;

	m_isAtStart = false;

	if (m_windowFrames > 1)
	{
		if (m_endFrame >= 0)
		{
			const ma_uint64 available = static_cast<ma_uint64>(std::max(0, m_endFrame - static_cast<int>(std::floor(m_position))));

			if (frames >= available)
			{
				m_isEnded = true;
				std::fill(m_window.begin(), m_window.end(), 0.0f);
				m_windowFrames = 1;
				m_position = 1.0;
				m_endFrame = -1;
				return;
			}

			m_position += static_cast<double>(frames);
			return;
		}

		const ma_uint64 available = static_cast<ma_uint64>(std::max(0, static_cast<int>(m_windowFrames) - static_cast<int>(std::floor(m_position))));

		if (frames < available)
		{
			m_position += static_cast<double>(frames);
			return;
		}

		frames -= available;
		std::fill(m_window.begin(), m_window.end(), 0.0f);
		m_windowFrames = 1;
		m_position = 1.0;
		m_endFrame = -1;
	}

	if (frames == 0)
		return;

	if (m_isStreamInitialized)
	{
		const bool isLooping = m_isLooping;

		if (isLooping != m_isStreamLooping)
		{
			ma_data_source_set_looping(&m_stream, isLooping);
			m_isStreamLooping = isLooping;
		}

		ma_uint64 remaining = frames;

		while (remaining > 0)
		{
			if (m_context.isOffline)
				ProcessJobs(m_context.pResourceManager);

			const ma_result state = ma_resource_manager_data_source_result(&m_stream);

			if (state == MA_BUSY)
				break;

			if (state != MA_SUCCESS)
			{
				m_isEnded = true;
				break;
			}

			ma_uint64 framesRead = 0;
			const ma_result result = ma_data_source_read_pcm_frames(&m_stream, nullptr, remaining, &framesRead);
			remaining -= framesRead;

			if (result != MA_SUCCESS && result != MA_BUSY)
			{
				m_isEnded = true;
				break;
			}

			if (framesRead == 0)
				break;
		}

		return;
	}

	const size_t channelCount = m_clip->GetChannelCount();
	const ma_uint64 length = m_clip->GetSamples().size() / channelCount;

	if (length == 0)
	{
		m_isEnded = true;
		return;
	}

	if (m_isLooping)
		m_cursor = (m_cursor + frames) % length;
	else if (m_cursor + frames >= length)
	{
		m_cursor = length;
		m_isEnded = true;
	}
	else
		m_cursor += frames;
}

bool SteamAudioVoice::FillWindow() noexcept
{
	const size_t channelCount = m_clip->GetChannelCount();

	// drop frames which are behind, one stays for the interpolation
	const unsigned int drop = std::min(static_cast<unsigned int>(m_position) - 1, m_windowFrames);

	if (drop > 0)
	{
		std::copy(m_window.begin() + static_cast<ptrdiff_t>(drop * channelCount), m_window.begin() + static_cast<ptrdiff_t>(m_windowFrames * channelCount), m_window.begin());

		m_windowFrames -= drop;
		m_position -= drop;

		if (m_endFrame >= 0)
			m_endFrame = std::max(m_endFrame - static_cast<int>(drop), 0);
	}

	const unsigned int space = windowCapacity - m_windowFrames;
	float* output = m_window.data() + m_windowFrames * channelCount;

	if (m_endFrame < 0)
	{
		bool isEnd = false;
		const unsigned int framesRead = ReadSource(output, space, isEnd);

		m_windowFrames += framesRead;

		if (isEnd)
			m_endFrame = static_cast<int>(m_windowFrames);

		return framesRead > 0 || isEnd;
	}

	// zeros after the end, so the last frames can be interpolated
	const unsigned int zeros = std::min(space, 32u);
	std::fill(output, output + zeros * channelCount, 0.0f);
	m_windowFrames += zeros;

	return zeros > 0;
}

unsigned int SteamAudioVoice::ReadSource(float* output, unsigned int frameCount, bool& isEnd) noexcept
{
	const size_t channelCount = m_clip->GetChannelCount();
	const bool isLooping = m_isLooping;

	if (m_isStreamInitialized)
	{
		if (m_context.isOffline)
			ProcessJobs(m_context.pResourceManager);

		const ma_result state = ma_resource_manager_data_source_result(&m_stream);

		if (state == MA_BUSY)
			return 0;

		if (state != MA_SUCCESS)
		{
			isEnd = true;
			return 0;
		}

		if (isLooping != m_isStreamLooping)
		{
			ma_data_source_set_looping(&m_stream, isLooping);
			m_isStreamLooping = isLooping;
		}

		ma_uint64 framesRead = 0;
		const ma_result result = ma_data_source_read_pcm_frames(&m_stream, output, frameCount, &framesRead);

		isEnd = result != MA_SUCCESS && result != MA_BUSY;

		return static_cast<unsigned int>(framesRead);
	}

	const std::vector<float>& samples = m_clip->GetSamples();
	const ma_uint64 length = samples.size() / channelCount;

	unsigned int framesRead = 0;

	while (framesRead < frameCount)
	{
		if (m_cursor >= length)
		{
			if (!isLooping)
			{
				isEnd = true;
				break;
			}

			m_cursor = 0;
		}

		const unsigned int count = static_cast<unsigned int>(std::min<ma_uint64>(frameCount - framesRead, length - m_cursor));
		const float* source = samples.data() + static_cast<size_t>(m_cursor) * channelCount;

		std::copy(source, source + count * channelCount, output + framesRead * channelCount);

		m_cursor += count;
		framesRead += count;
	}

	return framesRead;
}

void SteamAudioVoice::Spatialize(const SteamAudioVoiceParameters& parameters, float* output, float* reverbOutput, unsigned int frameCount, bool isAudible) noexcept
{
	const AudioOutputMode outputMode = parameters.useCheapSpatial ? AudioOutputMode::Speakers : m_context.pOutputMode->load();

	// out of range sources only keep their position in the clip
	if (!isAudible)
	{
		m_reverbSendGain = parameters.reverbSendGain;
		return;
	}

	// effects which hold nothing can just start in the wanted mode
	const bool isStarting = m_areEffectsReset;
	m_areEffectsReset = false;

	if (isStarting)
		m_lastOutputMode = outputMode;

	// the effects of a new mode run unheard for one block, so they hold the sound from before when the fade to them starts
	const bool isChanged = outputMode != m_lastOutputMode;
	const bool isSwitching = isChanged && m_isWarmingUp;
	const bool isWarmingUp = isChanged && !m_isWarmingUp;
	const bool isAbandoned = !isChanged && m_isWarmingUp; // changed back before the fade
	m_isWarmingUp = isWarmingUp;

	float* monoChannels[] = { m_mono.data() };
	float* directChannels[] = { m_direct.data() };
	float* stereoChannels[] = { m_planar.data(), m_planar.data() + frameCount };

	IPLAudioBuffer mono = { 1, static_cast<IPLint32>(frameCount), monoChannels };
	IPLAudioBuffer direct = { 1, static_cast<IPLint32>(frameCount), directChannels };
	IPLAudioBuffer stereo = { 2, static_cast<IPLint32>(frameCount), stereoChannels };

	// direct sound
	{
		int flags = IPL_DIRECTEFFECTFLAGS_APPLYDISTANCEATTENUATION | IPL_DIRECTEFFECTFLAGS_APPLYDIRECTIVITY;

		if (m_hasAirAbsorption)
			flags |= IPL_DIRECTEFFECTFLAGS_APPLYAIRABSORPTION;
		if (m_hasOcclusion)
			flags |= IPL_DIRECTEFFECTFLAGS_APPLYOCCLUSION;
		if (m_hasTransmission)
			flags |= IPL_DIRECTEFFECTFLAGS_APPLYTRANSMISSION;

		IPLDirectEffectParams params = {};
		params.flags = static_cast<IPLDirectEffectFlags>(flags);
		params.transmissionType = IPL_TRANSMISSIONTYPE_FREQDEPENDENT;
		params.distanceAttenuation = parameters.distanceGain;
		params.directivity = parameters.directivityGain;
		params.occlusion = parameters.occlusion;

		for (int band = 0; band < 3; band++)
		{
			params.airAbsorption[band] = parameters.airAbsorption[band];
			params.transmission[band] = parameters.transmission[band];
		}

		iplDirectEffectApply(m_directEffect, &params, &mono, &direct);

		// the effect goes a quarter of the way to a new gain in each block. A source which left its range
		// is processed until that has faded out, stopping earlier would click
		m_lastDistanceGain = parameters.distanceGain + (m_lastDistanceGain - parameters.distanceGain) * 0.75f;

		if (m_lastDistanceGain < 0.0001f)
			m_lastDistanceGain = 0.0f;

		m_lastDistanceGain = std::max(m_lastDistanceGain, parameters.distanceGain);
	}

	const auto apply = [&](AudioOutputMode mode, IPLAudioBuffer& target)
		{
			if (mode == AudioOutputMode::Headphones)
			{
				IPLBinauralEffectParams params = {};
				params.direction = parameters.direction;
				params.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
				params.spatialBlend = 1.0f;
				params.hrtf = m_context.hrtf;

				iplBinauralEffectApply(m_binauralEffect, &params, &direct, &target);
			}
			else
			{
				IPLPanningEffectParams params = { parameters.direction };
				iplPanningEffectApply(m_panningEffect, &params, &direct, &target);
			}
		};

	// a panner ramps from the direction of the block before. One which holds none would start in the middle, so it is given it first
	if ((isStarting || isWarmingUp) && outputMode == AudioOutputMode::Speakers)
		apply(outputMode, stereo);

	apply(outputMode, stereo);

	if (isChanged)
	{
		float* fadeChannels[] = { m_fadePlanar.data(), m_fadePlanar.data() + frameCount };
		IPLAudioBuffer fade = { 2, static_cast<IPLint32>(frameCount), fadeChannels };

		apply(m_lastOutputMode, fade);
		BlendModes(frameCount, isSwitching);
	}

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		output[frame * 2] = stereoChannels[0][frame];
		output[frame * 2 + 1] = stereoChannels[1][frame];
	}

	if (m_hasPaths)
		AddPath(parameters, output, frameCount, outputMode, isStarting, isSwitching);

	// send the spatialized direct and path signal to the shared reverb node before geometric reflections are added
	if (m_reverbSendGain < 0.0f)
		m_reverbSendGain = parameters.reverbSendGain;

	const float sendStart = m_reverbSendGain;
	const float sendEnd = parameters.reverbSendGain;

	if (reverbOutput != nullptr && (sendStart > 0.0f || sendEnd > 0.0f))
	{
		const float sendStep = (sendEnd - sendStart) / static_cast<float>(frameCount);

		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = sendStart + sendStep * static_cast<float>(frame + 1);

			reverbOutput[frame * 2] = output[frame * 2] * gain;
			reverbOutput[frame * 2 + 1] = output[frame * 2 + 1] * gain;
		}
	}

	m_reverbSendGain = sendEnd;

	if (m_reflectionEffect != nullptr)
		AddReflections(parameters, output, frameCount, outputMode, isSwitching);

	// effects which are not used any more start clean the next time
	if (isSwitching || isAbandoned)
	{
		const AudioOutputMode unused = isSwitching ? m_lastOutputMode
			: outputMode == AudioOutputMode::Headphones ? AudioOutputMode::Speakers : AudioOutputMode::Headphones;

		if (unused == AudioOutputMode::Headphones)
			iplBinauralEffectReset(m_binauralEffect);
		else
			iplPanningEffectReset(m_panningEffect);

		if (m_hasPaths)
		{
			if (unused == AudioOutputMode::Headphones)
				iplBinauralEffectReset(m_pathBinauralEffect);
			else
				iplPanningEffectReset(m_pathPanningEffect);
		}

		if (m_reflectionEffect != nullptr)
			iplAmbisonicsDecodeEffectReset(m_decodeEffects[static_cast<size_t>(unused)]);

		m_lastOutputMode = outputMode;
	}
}

// uses m_planar and m_fadePlanar, after the direct sound was taken out of them
void SteamAudioVoice::AddPath(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, AudioOutputMode outputMode, bool isStarting, bool isSwitching) noexcept
{
	const float target = parameters.pathGain;

	// a sound which starts has its way from the start, one which gets or loses it while it sounds is faded
	if (isStarting)
		m_pathGain = target;

	if (target <= 0.0f && m_pathGain <= 0.0f)
	{
		if (m_isPathActive)
		{
			iplDirectEffectReset(m_pathFilter);
			iplBinauralEffectReset(m_pathBinauralEffect);
			iplPanningEffectReset(m_pathPanningEffect);
			m_isPathActive = false;
		}

		return;
	}

	const float step = (target - m_pathGain) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
		m_pathInput[frame] = m_mono[frame] * (m_pathGain + step * static_cast<float>(frame + 1));

	const bool isNew = !m_isPathActive;
	m_pathGain = target;
	m_isPathActive = true;

	float* inputChannels[] = { m_pathInput.data() };
	float* filteredChannels[] = { m_pathFiltered.data() };
	float* stereoChannels[] = { m_planar.data(), m_planar.data() + frameCount };

	IPLAudioBuffer input = { 1, static_cast<IPLint32>(frameCount), inputChannels };
	IPLAudioBuffer filtered = { 1, static_cast<IPLint32>(frameCount), filteredChannels };
	IPLAudioBuffer stereo = { 2, static_cast<IPLint32>(frameCount), stereoChannels };

	// the direct effect serves as a filter of three bands
	{
		IPLDirectEffectParams params = {};
		params.flags = IPL_DIRECTEFFECTFLAGS_APPLYAIRABSORPTION;

		for (int band = 0; band < 3; band++)
			params.airAbsorption[band] = parameters.pathBands[band];

		iplDirectEffectApply(m_pathFilter, &params, &input, &filtered);
	}

	const auto apply = [&](AudioOutputMode mode, IPLAudioBuffer& destination)
		{
			if (mode == AudioOutputMode::Headphones)
			{
				IPLBinauralEffectParams params = {};
				params.direction = parameters.pathDirection;
				params.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
				params.spatialBlend = 1.0f;
				params.hrtf = m_context.hrtf;

				iplBinauralEffectApply(m_pathBinauralEffect, &params, &filtered, &destination);
			}
			else
			{
				IPLPanningEffectParams params = { parameters.pathDirection };
				iplPanningEffectApply(m_pathPanningEffect, &params, &filtered, &destination);
			}
		};

	// as for the direct sound, a panner is given the direction before it is heard
	if (isNew && outputMode == AudioOutputMode::Speakers)
		apply(outputMode, stereo);

	apply(outputMode, stereo);

	if (outputMode != m_lastOutputMode)
	{
		float* fadeChannels[] = { m_fadePlanar.data(), m_fadePlanar.data() + frameCount };
		IPLAudioBuffer fade = { 2, static_cast<IPLint32>(frameCount), fadeChannels };

		apply(m_lastOutputMode, fade);
		BlendModes(frameCount, isSwitching);
	}

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		output[frame * 2] += stereoChannels[0][frame];
		output[frame * 2 + 1] += stereoChannels[1][frame];
	}
}

void SteamAudioVoice::BlendModes(unsigned int frameCount, bool isSwitching) noexcept
{
	for (unsigned int channel = 0; channel < 2; channel++)
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const size_t index = static_cast<size_t>(channel) * frameCount + frame;
			const float weight = isSwitching ? static_cast<float>(frame + 1) / static_cast<float>(frameCount) : 0.0f;

			m_planar[index] = m_fadePlanar[index] + (m_planar[index] - m_fadePlanar[index]) * weight;
		}
}

void SteamAudioVoice::ApplyEffects(unsigned int frameCount) noexcept
{
	for (unsigned int frame = 0; frame < frameCount; frame++)
		m_effectSamples[frame * 2] = m_effectSamples[frame * 2 + 1] = m_mono[frame];

	m_effects.Process(m_effectSamples.data(), frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
		m_mono[frame] = 0.5f * (m_effectSamples[frame * 2] + m_effectSamples[frame * 2 + 1]);
}

void SteamAudioVoice::UpdateHistory(const SteamAudioVoiceParameters& parameters, bool isFed) noexcept
{
	if (isFed)
		m_waitBlocks = m_maxWaitBlocks;
	else if (m_waitBlocks > 0)
		m_waitBlocks--;

	// parameters from before this play say nothing about it yet
	const bool isPending = parameters.isReflectionsPending || parameters.restart != m_currentRestart;
	const bool hasArrived = parameters.reflectionsIr != nullptr && parameters.reflectionsGain > 0.0f && m_historyCount > 0;

	if (!hasArrived)
	{
		// only an effect which holds nothing can be given the input later, a ringing one goes on as it is
		if (!isPending || m_isReflecting || m_waitBlocks == 0)
		{
			m_historyCount = 0;
			return;
		}

		if (!isFed && m_historyCount == 0)
			return; // silence in front is not needed
	}

	const size_t frameSize = m_mono.size();
	const size_t capacity = m_history.size() / frameSize;
	const size_t index = (m_historyStart + m_historyCount) % capacity;

	std::copy(m_mono.begin(), m_mono.end(), m_history.begin() + static_cast<ptrdiff_t>(index * frameSize));

	// the oldest block makes place when it is full
	if (m_historyCount < capacity)
		m_historyCount++;
	else
		m_historyStart = static_cast<unsigned int>((m_historyStart + 1) % capacity);
}

void SteamAudioVoice::AddReflections(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, AudioOutputMode outputMode, bool isSwitching) noexcept
{
	if (parameters.reflectionsIr == nullptr)
		return;

	float* inputChannels[] = { m_reflectionsInput.data() };
	constexpr int channelCount = SteamAudioSimulation::reflectionsChannelCount;

	float* ambisonicsChannels[channelCount];
	float* stereoChannels[] = { m_planar.data(), m_planar.data() + frameCount };

	for (int channel = 0; channel < channelCount; channel++)
		ambisonicsChannels[channel] = m_ambisonics.data() + static_cast<size_t>(channel) * frameCount;

	IPLAudioBuffer input = { 1, static_cast<IPLint32>(frameCount), inputChannels };
	IPLAudioBuffer ambisonics = { channelCount, static_cast<IPLint32>(frameCount), ambisonicsChannels };
	IPLAudioBuffer stereo = { 2, static_cast<IPLint32>(frameCount), stereoChannels };

	IPLReflectionEffectParams reflectionParams = {};
	reflectionParams.type = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
	reflectionParams.ir = parameters.reflectionsIr;
	reflectionParams.numChannels = channelCount;
	reflectionParams.irSize = m_context.reflectionIrSize;

	IPLAmbisonicsDecodeEffectParams decodeParams = {};
	decodeParams.order = SteamAudioSimulation::reflectionsOrder;
	decodeParams.hrtf = m_context.hrtf;
	decodeParams.orientation = parameters.listener;

	const auto decode = [&](AudioOutputMode mode, IPLAudioBuffer& target)
		{
			decodeParams.binaural = mode == AudioOutputMode::Headphones ? IPL_TRUE : IPL_FALSE;
			iplAmbisonicsDecodeEffectApply(m_decodeEffects[static_cast<size_t>(mode)], &decodeParams, &ambisonics, &target);

			if (mode == AudioOutputMode::Speakers)
				for (unsigned int channel = 0; channel < 2; channel++)
					for (unsigned int frame = 0; frame < frameCount; frame++)
						target.data[channel][frame] *= speakerReflectionsGain;
		};

	bool isJoining = false;

	// the reflections have arrived late. The input from before goes through without being heard, all at once
	if (m_historyCount > 0 && parameters.reflectionsGain > 0.0f)
	{
		const size_t capacity = m_history.size() / frameCount;

		// the last block of the history is the present one, which is processed below
		for (; m_historyCount > 1; m_historyCount--)
		{
			const float* block = m_history.data() + static_cast<size_t>(m_historyStart) * frameCount;

			for (unsigned int frame = 0; frame < frameCount; frame++)
				m_reflectionsInput[frame] = block[frame] * parameters.reflectionsGain;

			// without channels to process the effect only remembers the input, which costs next to nothing
			// the decoder holds sound too, the block before the first heard one is made in full for it
			const bool isLast = m_historyCount == 2;
			reflectionParams.numChannels = isLast ? channelCount : 0;

			iplReflectionEffectApply(m_reflectionEffect, &reflectionParams, &input, &ambisonics, nullptr);

			if (isLast)
				decode(outputMode, stereo);

			m_historyStart = static_cast<unsigned int>((m_historyStart + 1) % capacity);
		}

		reflectionParams.numChannels = channelCount;
		m_historyCount = 0;
		m_reflectionsSend = parameters.reflectionsGain;
		isJoining = true;

		m_tail = std::max(m_tail, static_cast<long long>(m_context.reflectionIrSize) + 2 * static_cast<long long>(frameCount) + m_effects.GetTailFrames());
	}

	// the input is ramped, so joining or leaving the reflecting sources does not click
	const float sendStart = m_reflectionsSend;
	const float sendEnd = parameters.reflectionsGain;
	m_reflectionsSend = sendEnd;

	if (sendStart > 0.0f || sendEnd > 0.0f || isJoining)
	{
		m_isReflecting = true;
		m_reflectionTailFrames = static_cast<unsigned int>(m_context.reflectionIrSize) + static_cast<unsigned int>(static_cast<float>(m_context.audioSettings.samplingRate) * 0.25f);
	}

	if (!m_isReflecting)
		return;

	if (sendStart <= 0.0f && sendEnd <= 0.0f)
	{
		m_reflectionTailFrames -= std::min(m_reflectionTailFrames, frameCount);

		if (m_reflectionTailFrames == 0 || (m_reflectionsLevel >= 0.0f && m_reflectionsLevel <= 0.0f && parameters.reflectionsLevel <= 0.0f))
		{
			iplReflectionEffectReset(m_reflectionEffect);

			for (IPLAmbisonicsDecodeEffect decodeEffect : m_decodeEffects)
				iplAmbisonicsDecodeEffectReset(decodeEffect);

			m_isReflecting = false;
			m_reflectionsLevel = 0.0f;
			return;
		}
	}

	const float sendStep = (sendEnd - sendStart) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
		m_reflectionsInput[frame] = m_mono[frame] * (sendStart + sendStep * static_cast<float>(frame + 1));

	iplReflectionEffectApply(m_reflectionEffect, &reflectionParams, &input, &ambisonics, nullptr);

	decode(outputMode, stereo);

	if (outputMode != m_lastOutputMode)
	{
		float* fadeChannels[] = { m_fadePlanar.data(), m_fadePlanar.data() + frameCount };
		IPLAudioBuffer fade = { 2, static_cast<IPLint32>(frameCount), fadeChannels };

		decode(m_lastOutputMode, fade);
		BlendModes(frameCount, isSwitching);
	}

	// the level follows how well the source is heard, which also reaches what is already ringing
	if (m_reflectionsLevel < 0.0f)
		m_reflectionsLevel = parameters.reflectionsLevel;

	const float levelStart = m_reflectionsLevel;
	const float levelChange = static_cast<float>(frameCount) / (reflectionsLevelTime * static_cast<float>(m_context.audioSettings.samplingRate));
	m_reflectionsLevel = std::clamp(parameters.reflectionsLevel, levelStart - levelChange, levelStart + levelChange);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		const float progress = static_cast<float>(frame + 1) / static_cast<float>(frameCount);

		// reflections which arrive late are faded in
		const float gain = (levelStart + (m_reflectionsLevel - levelStart) * progress) * (isJoining ? progress : 1.0f);

		output[frame * 2] += stereoChannels[0][frame] * gain;
		output[frame * 2 + 1] += stereoChannels[1][frame] * gain;
	}
}
