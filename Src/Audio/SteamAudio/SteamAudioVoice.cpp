#include "SteamAudioVoice.h"
#include "Audio/SteamAudio/SteamAudioClip.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr unsigned int windowCapacity = 2048;
	constexpr unsigned int stopRampFrames = 128;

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

SteamAudioVoice::SteamAudioVoice(const SteamAudioVoiceContext& context, std::shared_ptr<SteamAudioClip> clip, bool isLooping, bool isSpatial, bool hasReflections, bool hasOcclusion, bool hasTransmission, bool hasAirAbsorption)
	:
	m_context(context),
	m_clip(std::move(clip)),
	m_isSpatial(isSpatial),
	m_hasReflections(isSpatial && hasReflections),
	m_hasOcclusion(hasOcclusion),
	m_hasTransmission(hasOcclusion && hasTransmission),
	m_hasAirAbsorption(hasAirAbsorption),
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
				ma_resource_manager_data_source_init(m_context.pResourceManager, m_clip->GetPath().c_str(), flags, nullptr, &m_stream) != MA_SUCCESS);

			m_isStreamInitialized = true;
			m_isStreamLooping = isLooping;

			if (m_context.isOffline)
				ProcessJobs(m_context.pResourceManager);
		}

		if (m_isSpatial)
			CreateEffects();

		Initialize(*m_context.pGraph, false);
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
	m_direct.resize(frameSize);
	m_planar.resize(frameSize * 2);

	IPLDirectEffectSettings directSettings = { 1 };
	SteamAudioConversions::CheckStatus(iplDirectEffectCreate(m_context.context, &audioSettings, &directSettings, &m_directEffect), "Failed to create audio direct effect");

	IPLBinauralEffectSettings binauralSettings = { m_context.hrtf };
	SteamAudioConversions::CheckStatus(iplBinauralEffectCreate(m_context.context, &audioSettings, &binauralSettings, &m_binauralEffect), "Failed to create audio binaural effect");

	IPLSpeakerLayout stereo = {};
	stereo.type = IPL_SPEAKERLAYOUTTYPE_STEREO;

	IPLPanningEffectSettings panningSettings = { stereo };
	SteamAudioConversions::CheckStatus(iplPanningEffectCreate(m_context.context, &audioSettings, &panningSettings, &m_panningEffect), "Failed to create audio panning effect");

	if (!m_hasReflections)
		return;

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
	SteamAudioConversions::CheckStatus(iplAmbisonicsDecodeEffectCreate(m_context.context, &audioSettings, &decodeSettings, &m_decodeEffect), "Failed to create audio ambisonics effect");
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
	iplReflectionEffectRelease(&m_reflectionEffect);
	iplAmbisonicsDecodeEffectRelease(&m_decodeEffect);
}

void SteamAudioVoice::Play()
{
	if (m_ended == m_restart)
		m_restart++;

	m_playRequested = true;
}

void SteamAudioVoice::Pause()
{
	m_playRequested = false;
}

void SteamAudioVoice::Stop()
{
	m_playRequested = false;
	m_restart++;
}

bool SteamAudioVoice::IsPlaying() const
{
	return m_playRequested && m_ended != m_restart;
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
	m_parameters.Write(parameters);
}

SteamAudioEffectChain& SteamAudioVoice::GetEffects()
{
	return m_effects;
}

void SteamAudioVoice::Process(const float* input, float* output, unsigned int frameCount) noexcept
{
	std::fill(output, output + static_cast<size_t>(frameCount) * 2, 0.0f);

	// the graph is created with blocks of the frame size, which Steam Audio depends on
	if (frameCount != static_cast<unsigned int>(m_context.audioSettings.frameSize))
		return;

	const SteamAudioVoiceParameters& parameters = m_parameters.Read();

	const bool playRequested = m_playRequested;
	const unsigned int restart = m_restart;
	bool isRestarting = restart != m_currentRestart;

	// a sound which is heard fades out over this block before it starts over
	if (isRestarting && m_appliedGain <= 0.0f && m_tail <= 0)
	{
		ResetProcessing();
		Rewind();
		m_currentRestart = restart;
		isRestarting = false;
	}

	const bool isPlaying = playRequested && !isRestarting && m_ended != m_currentRestart && parameters.isReady;

	UpdateVolume(frameCount);

	if (!isPlaying && !isRestarting && m_appliedGain <= 0.0f && m_tail <= 0)
	{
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
		// a sound starting from its beginning keeps its attack, a resumed one is faded in
		if (m_isAtStart && isPlaying)
			m_appliedGain = m_volume;

		gainStart = m_appliedGain;
		gainEnd = isPlaying ? m_volume : 0.0f;

		const float rate = static_cast<float>(m_clip->GetDataSampleRate()) / static_cast<float>(m_context.audioSettings.samplingRate);
		const float ratio = std::clamp(m_pitch * parameters.doppler * rate, 1.0f / 16.0f, 16.0f);

		if (m_ratio == 0.0f)
			m_ratio = ratio;

		ReadClip(frameCount, m_ratio, ratio);
		m_ratio = ratio;

		isFed = true;
	}

	m_appliedGain = m_isEnded ? 0.0f : gainEnd;

	if (m_isEnded)
		m_ended = m_currentRestart;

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

	const bool isAudible = !m_isSpatial || parameters.distanceGain > 0.0f || m_lastDistanceGain > 0.0f || m_isReflecting || parameters.reflectionsGain > 0.0f;

	// tail
	{
		long long tail = m_tail - frameCount;

		if (isFed && isAudible)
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

		Spatialize(parameters, output, frameCount, isAudible);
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

	m_effects.Process(output, frameCount);

	if (isRestarting)
	{
		// old sound ends here, including its tails
		for (unsigned int frame = 0; frame < frameCount; frame++)
		{
			const float gain = frame < stopRampFrames ? 1.0f - static_cast<float>(frame + 1) / static_cast<float>(stopRampFrames) : 0.0f;

			output[frame * 2] *= gain;
			output[frame * 2 + 1] *= gain;
		}

		ResetProcessing();
		Rewind();
		m_currentRestart = restart;
		m_isSounding = false;

		return;
	}

	const bool isOver = (!isPlaying || m_isEnded) && m_tail <= 0 && m_appliedGain <= 0.0f;

	if (isOver)
	{
		ResetProcessing();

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
	if (m_isStreamInitialized && !m_isAtStart)
	{
		ma_data_source_seek_to_pcm_frame(&m_stream, 0);

		if (m_context.isOffline)
			ProcessJobs(m_context.pResourceManager);
	}

	std::fill(m_window.begin(), m_window.end(), 0.0f);
	m_windowFrames = 1;
	m_position = 1.0;
	m_endFrame = -1;
	m_cursor = 0;
	m_ratio = 0.0f;
	m_isEnded = false;
	m_isAtStart = true;
}

void SteamAudioVoice::ResetProcessing() noexcept
{
	m_appliedGain = 0.0f;
	m_tail = 0;
	m_reflectionsSend = 0.0f;
	m_isReflecting = false;
	m_lastDistanceGain = 0.0f;

	m_effects.Reset();

	if (m_areEffectsReset)
		return;

	iplDirectEffectReset(m_directEffect);
	iplBinauralEffectReset(m_binauralEffect);
	iplPanningEffectReset(m_panningEffect);

	if (m_reflectionEffect != nullptr)
	{
		iplReflectionEffectReset(m_reflectionEffect);
		iplAmbisonicsDecodeEffectReset(m_decodeEffect);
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

		m_position += ratioStart + ratioStep * static_cast<float>(frame + 1);
		m_isAtStart = false;
	}

	// a clip which ends exactly with the block has ended already
	if (m_endFrame >= 0 && static_cast<int>(m_position) >= m_endFrame)
		m_isEnded = true;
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

void SteamAudioVoice::Spatialize(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount, bool isAudible) noexcept
{
	const AudioOutputMode outputMode = *m_context.pOutputMode;

	// out of range sources only keep their position in the clip
	if (!isAudible)
		return;

	m_areEffectsReset = false;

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

		m_lastDistanceGain = parameters.distanceGain;
	}

	if (outputMode != m_lastOutputMode)
	{
		iplBinauralEffectReset(m_binauralEffect);
		iplPanningEffectReset(m_panningEffect);
		m_lastOutputMode = outputMode;
	}

	if (outputMode == AudioOutputMode::Headphones)
	{
		IPLBinauralEffectParams params = {};
		params.direction = parameters.direction;
		params.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
		params.spatialBlend = 1.0f;
		params.hrtf = m_context.hrtf;

		iplBinauralEffectApply(m_binauralEffect, &params, &direct, &stereo);
	}
	else
	{
		IPLPanningEffectParams params = { parameters.direction };
		iplPanningEffectApply(m_panningEffect, &params, &direct, &stereo);
	}

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		output[frame * 2] = stereoChannels[0][frame];
		output[frame * 2 + 1] = stereoChannels[1][frame];
	}

	if (m_reflectionEffect != nullptr)
		AddReflections(parameters, output, frameCount);
}

void SteamAudioVoice::AddReflections(const SteamAudioVoiceParameters& parameters, float* output, unsigned int frameCount) noexcept
{
	if (parameters.reflectionsIr == nullptr)
		return;

	// the input is ramped, so joining or leaving the reflecting sources does not click
	const float sendStart = m_reflectionsSend;
	const float sendEnd = parameters.reflectionsGain;
	m_reflectionsSend = sendEnd;

	if (sendStart > 0.0f || sendEnd > 0.0f)
		m_isReflecting = true;

	if (!m_isReflecting)
		return;

	const float sendStep = (sendEnd - sendStart) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
		m_reflectionsInput[frame] = m_mono[frame] * (sendStart + sendStep * static_cast<float>(frame + 1));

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

	iplReflectionEffectApply(m_reflectionEffect, &reflectionParams, &input, &ambisonics, nullptr);

	IPLAmbisonicsDecodeEffectParams decodeParams = {};
	decodeParams.order = SteamAudioSimulation::reflectionsOrder;
	decodeParams.hrtf = m_context.hrtf;
	decodeParams.orientation = parameters.listener;
	decodeParams.binaural = m_lastOutputMode == AudioOutputMode::Headphones ? IPL_TRUE : IPL_FALSE;

	iplAmbisonicsDecodeEffectApply(m_decodeEffect, &decodeParams, &ambisonics, &stereo);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		output[frame * 2] += stereoChannels[0][frame];
		output[frame * 2 + 1] += stereoChannels[1][frame];
	}
}
