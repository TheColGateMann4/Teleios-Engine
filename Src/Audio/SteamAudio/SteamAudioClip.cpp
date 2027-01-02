#include "SteamAudioClip.h"
#include "Assets/AssetLibrary.h"
#include "Assets/AudioFile.h"
#include "Audio/SteamAudio/MiniaudioInclude.h"
#include "Audio/SteamAudio/SteamAudioVfs.h"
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

		// data has to stay until the decoder is destroyed
		bool Open(std::span<const std::byte> data, unsigned int sampleRate)
		{
			// zero keeps the channels of the file
			const ma_decoder_config config = SoundDecoding::MakeDecoderConfig(0, sampleRate);
			isInitialized = ma_decoder_init_memory(data.data(), data.size(), &config, &decoder) == MA_SUCCESS;

			return isInitialized;
		}

		ma_decoder decoder = {};
		bool isInitialized = false;
	};
}

std::shared_ptr<SteamAudioClip> SteamAudioClip::Load(const std::string& path, AudioLoadMode mode, unsigned int engineSampleRate)
{
	const AssetLibrary& library = AssetLibrary::GetShared();
	const AssetId id = library.Require(path, AssetType::Audio);

	std::shared_ptr<SteamAudioClip> clip = std::make_shared<SteamAudioClip>();
	clip->m_path = path;
	clip->m_isStreamed = mode == AudioLoadMode::Stream;
	clip->m_dataSampleRate = engineSampleRate;

	if (clip->m_isStreamed)
	{
		const std::filesystem::path importedFile = library.GetFilePath(id, AssetType::Audio);
		const AudioFormat format = AudioFile::Locate(importedFile).format;

		clip->m_streamName = SteamAudioVfs::MakeName(importedFile);
		clip->m_channelCount = format.channelCount;
		clip->m_sampleRate = format.sampleRate;

		// the stored length, miniaudio doesn't know the length of a Vorbis stream
		clip->m_duration = static_cast<float>(static_cast<double>(format.frameCount) / format.sampleRate);
		clip->m_dataLength = static_cast<std::uint64_t>(format.frameCount) * engineSampleRate / format.sampleRate;

		return clip;
	}

	const AudioContent content = AudioFile::Read(library.Load(id, AssetType::Audio, AudioFile::version));

	clip->m_channelCount = content.format.channelCount;
	clip->m_sampleRate = content.format.sampleRate;

	const std::string decodeError = "Imported audio file can't be decoded, import it again: " + path;

	Decoder data;
	THROW_INTERNAL_ERROR_IF(decodeError.c_str(), !data.Open(content.source, engineSampleRate));
	THROW_INTERNAL_ERROR_IF(decodeError.c_str(), data.decoder.outputChannels != clip->m_channelCount);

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
	clip->m_dataLength = frameCount;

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
		clip->m_dataLength = inputFrames;
		return clip;
	}

	const ma_uint64 capacity = inputFrames * engineSampleRate / sampleRate + 16;
	clip->m_samples.resize(static_cast<size_t>(capacity) * channelCount);

	const ma_uint64 frameCount = ma_convert_frames(clip->m_samples.data(), capacity, ma_format_f32, channelCount, engineSampleRate,
		samples.data(), inputFrames, ma_format_f32, channelCount, sampleRate);

	THROW_INTERNAL_ERROR_IF("Failed to resample audio clip", frameCount == 0);

	clip->m_samples.resize(static_cast<size_t>(frameCount) * channelCount);
	clip->m_dataLength = frameCount;

	return clip;
}

AudioLoadMode SteamAudioClip::GetLoadMode() const
{
	return m_isStreamed ? AudioLoadMode::Stream : AudioLoadMode::Decode;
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

const std::string& SteamAudioClip::GetStreamName() const
{
	return m_streamName;
}

const std::vector<float>& SteamAudioClip::GetSamples() const
{
	return m_samples;
}

unsigned int SteamAudioClip::GetDataSampleRate() const
{
	return m_dataSampleRate;
}

std::uint64_t SteamAudioClip::GetDataLength() const
{
	return m_dataLength;
}
