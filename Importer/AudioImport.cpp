#include "TypeImporter.h"
#include "Assets/AssetFile.h"
#include "Assets/AudioFile.h"
#include "Audio/SteamAudio/MiniaudioInclude.h"
#include "Macros/ErrorMacros.h"

#include <format>

namespace
{
	// also raise it when the frames of the same file are counted in another way
	constexpr std::uint32_t importerVersion = 1;

	std::vector<std::string> FindDependencies(const std::filesystem::path&, const AssetListEntry&)
	{
		return {};
	}

	struct Decoder
	{
		~Decoder()
		{
			if (isInitialized)
				ma_decoder_uninit(&decoder);
		}

		ma_decoder decoder = {};
		bool isInitialized = false;
	};

	// decodes all of the source, which checks it and counts its frames at its own rate
	AudioFormat Measure(std::span<const std::byte> source, const std::string& path)
	{
		const std::string decodeError = std::format("Audio file can't be decoded, WAV, FLAC, MP3 and OGG Vorbis are supported: {}", path);

		ma_decoder_config config = SoundDecoding::MakeDecoderConfig(0, 0);

		// no other decoder may take an OGG file which isn't Vorbis
		if (source.size() >= 4 && std::memcmp(source.data(), "OggS", 4) == 0)
			config.encodingFormat = ma_encoding_format_vorbis;

		Decoder file;
		file.isInitialized = ma_decoder_init_memory(source.data(), source.size(), &config, &file.decoder) == MA_SUCCESS;

		THROW_INTERNAL_ERROR_IF(decodeError.c_str(), !file.isInitialized);

		AudioFormat format;
		format.channelCount = file.decoder.outputChannels;
		format.sampleRate = file.decoder.outputSampleRate;

		THROW_INTERNAL_ERROR_IF(std::format("Audio file has more than 8 channels: {}", path).c_str(), format.channelCount > AudioFile::maxChannelCount);

		constexpr ma_uint64 chunkFrames = 4096;
		std::vector<float> samples(chunkFrames * format.channelCount);

		while (true)
		{
			ma_uint64 framesRead = 0;
			const ma_result result = ma_decoder_read_pcm_frames(&file.decoder, samples.data(), chunkFrames, &framesRead);

			format.frameCount += framesRead;

			if (result != MA_SUCCESS || framesRead == 0)
			{
				THROW_INTERNAL_ERROR_IF(decodeError.c_str(), result != MA_SUCCESS && result != MA_AT_END);
				break;
			}
		}

		THROW_INTERNAL_ERROR_IF(std::format("Audio file holds no samples: {}", path).c_str(), format.frameCount == 0);

		return format;
	}

	ImportOutput Import(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		const std::string path = entry.path;

		THROW_INTERNAL_ERROR_IF(std::format("Audio files have no settings: {}", path).c_str(), !entry.settings.empty());

		const std::optional<std::string> file = AssetFile::ReadText(root / entry.path);

		THROW_INTERNAL_ERROR_IF(std::format("Could not read {}", path).c_str(), !file);

		const std::span<const std::byte> bytes = std::as_bytes(std::span(*file));

		AudioContent audio;
		audio.format = Measure(bytes, path);
		audio.source.assign(bytes.begin(), bytes.end());

		return { AudioFile::Write(audio), {} };
	}
}

const TypeImporter audioImporter = { AssetType::Audio, importerVersion, AudioFile::version, FindDependencies, Import };
