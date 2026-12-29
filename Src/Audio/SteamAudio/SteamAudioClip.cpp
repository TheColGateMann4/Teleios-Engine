#include "SteamAudioClip.h"
#include "Audio/SteamAudio/MiniaudioInclude.h"
#include "Macros/ErrorMacros.h"

namespace
{
	struct Decoder
	{
		~Decoder()
		{
			if (isInitialized)
				ma_decoder_uninit(&decoder);
		}

		bool Open(const std::string& path, unsigned int sampleRate)
		{
			// zero keeps the channels, and the rate of the file
			const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, sampleRate);
			isInitialized = ma_decoder_init_file(path.c_str(), &config, &decoder) == MA_SUCCESS;

			return isInitialized;
		}

		ma_decoder decoder = {};
		bool isInitialized = false;
	};
}

std::shared_ptr<SteamAudioClip> SteamAudioClip::Load(const std::string& path, AudioLoadMode mode, unsigned int engineSampleRate)
{
	std::error_code errorCode;

	THROW_INTERNAL_ERROR_IF(("Audio file does not exist: " + path).c_str(), !std::filesystem::is_regular_file(path, errorCode));

	const std::string decodeError = "Audio file can't be decoded, WAV, FLAC and MP3 are supported: " + path;

	std::shared_ptr<SteamAudioClip> clip = std::make_shared<SteamAudioClip>();
	clip->m_path = path;
	clip->m_isStreamed = mode == AudioLoadMode::Stream;
	clip->m_dataSampleRate = engineSampleRate;

	// the file is opened once at its own rate for information about it
	ma_uint64 fileFrameCount = 0;
	{
		Decoder file;
		THROW_INTERNAL_ERROR_IF(decodeError.c_str(), !file.Open(path, 0));

		clip->m_channelCount = file.decoder.outputChannels;
		clip->m_sampleRate = file.decoder.outputSampleRate;

		if (ma_decoder_get_length_in_pcm_frames(&file.decoder, &fileFrameCount) != MA_SUCCESS)
			fileFrameCount = 0;
	}

	THROW_INTERNAL_ERROR_IF(("Audio file has more than 8 channels: " + path).c_str(), clip->m_channelCount > maxChannelCount);

	if (clip->m_isStreamed)
	{
		THROW_INTERNAL_ERROR_IF(decodeError.c_str(), fileFrameCount == 0);

		clip->m_duration = static_cast<float>(static_cast<double>(fileFrameCount) / clip->m_sampleRate);

		return clip;
	}

	Decoder data;
	THROW_INTERNAL_ERROR_IF(decodeError.c_str(), !data.Open(path, engineSampleRate));

	constexpr ma_uint64 chunkFrames = 4096;
	const size_t channelCount = clip->m_channelCount;
	size_t frameCount = 0;

	while (true)
	{
		clip->m_samples.resize((frameCount + chunkFrames) * channelCount);

		ma_uint64 framesRead = 0;
		const ma_result result = ma_decoder_read_pcm_frames(&data.decoder, clip->m_samples.data() + frameCount * channelCount, chunkFrames, &framesRead);

		frameCount += static_cast<size_t>(framesRead);

		if (result != MA_SUCCESS || framesRead == 0)
		{
			THROW_INTERNAL_ERROR_IF(decodeError.c_str(), result != MA_SUCCESS && result != MA_AT_END);
			break;
		}
	}

	THROW_INTERNAL_ERROR_IF(("Audio file holds no samples: " + path).c_str(), frameCount == 0);

	clip->m_samples.resize(frameCount * channelCount);
	clip->m_samples.shrink_to_fit();
	clip->m_duration = static_cast<float>(static_cast<double>(frameCount) / engineSampleRate);

	return clip;
}

std::shared_ptr<SteamAudioClip> SteamAudioClip::Create(std::span<const float> samples, unsigned int channelCount, unsigned int sampleRate, unsigned int engineSampleRate)
{
	THROW_INTERNAL_ERROR_IF("Audio clip needs from 1 to 8 channels", channelCount == 0 || channelCount > maxChannelCount);
	THROW_INTERNAL_ERROR_IF("Audio clip sample rate has to be in range from 1000 to 384000", sampleRate < 1000 || sampleRate > 384000);
	THROW_INTERNAL_ERROR_IF("Audio clip needs samples", samples.empty());
	THROW_INTERNAL_ERROR_IF("Audio clip sample count has to be a multiple of the channel count", samples.size() % channelCount != 0);

	for (float sample : samples)
	{
		THROW_INTERNAL_ERROR_IF("Audio clip samples have to be finite", !std::isfinite(sample));
	}

	std::shared_ptr<SteamAudioClip> clip = std::make_shared<SteamAudioClip>();
	clip->m_channelCount = channelCount;
	clip->m_sampleRate = sampleRate;
	clip->m_dataSampleRate = engineSampleRate;

	const ma_uint64 inputFrames = samples.size() / channelCount;
	clip->m_duration = static_cast<float>(static_cast<double>(inputFrames) / sampleRate);

	if (sampleRate == engineSampleRate)
	{
		clip->m_samples.assign(samples.begin(), samples.end());
		return clip;
	}

	const ma_uint64 capacity = inputFrames * engineSampleRate / sampleRate + 16;
	clip->m_samples.resize(static_cast<size_t>(capacity) * channelCount);

	const ma_uint64 frameCount = ma_convert_frames(clip->m_samples.data(), capacity, ma_format_f32, channelCount, engineSampleRate,
		samples.data(), inputFrames, ma_format_f32, channelCount, sampleRate);

	THROW_INTERNAL_ERROR_IF("Failed to resample audio clip", frameCount == 0);

	clip->m_samples.resize(static_cast<size_t>(frameCount) * channelCount);

	return clip;
}

unsigned int SteamAudioClip::GetChannelCount() const
{
	return m_channelCount;
}

unsigned int SteamAudioClip::GetSampleRate() const
{
	return m_sampleRate;
}

float SteamAudioClip::GetDuration() const
{
	return m_duration;
}

bool SteamAudioClip::IsStreamed() const
{
	return m_isStreamed;
}

const std::string& SteamAudioClip::GetPath() const
{
	return m_path;
}

const std::vector<float>& SteamAudioClip::GetSamples() const
{
	return m_samples;
}

unsigned int SteamAudioClip::GetDataSampleRate() const
{
	return m_dataSampleRate;
}
