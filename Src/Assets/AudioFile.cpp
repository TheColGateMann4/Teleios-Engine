#include "AudioFile.h"
#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Macros/ErrorMacros.h"
#include "Networking/PacketReader.h"

#include <array>
#include <string>

namespace
{
	void Check(bool isRight, const char* reason)
	{
		if (!isRight)
		{
			THROW_INTERNAL_ERROR((std::string("Audio content: ") + reason).c_str());
		}
	}

	void CheckFormat(const AudioFormat& format)
	{
		Check(format.channelCount >= 1 && format.channelCount <= AudioFile::maxChannelCount, "it needs from 1 to 8 channels");
		Check(format.sampleRate >= AudioFile::minSampleRate && format.sampleRate <= AudioFile::maxSampleRate, "the sample rate has to be in range from 1000 to 384000");
		Check(format.frameCount > 0, "it has no samples");
	}

	// header holds headerSize bytes, the source follows it up to contentSize
	AudioFormat ReadHeader(std::span<const std::byte> header, std::uint64_t contentSize)
	{
		PacketReader values(header);

		AudioFormat format;
		format.channelCount = values.Read<std::uint32_t>();
		format.sampleRate = values.Read<std::uint32_t>();
		format.frameCount = values.Read<std::uint64_t>();

		const std::uint64_t sourceSize = values.Read<std::uint64_t>();

		CheckFormat(format);
		Check(sourceSize > 0, "the source is empty");
		Check(sourceSize == contentSize - AudioFile::headerSize, "the size of the content is wrong");

		return format;
	}
}

std::vector<std::byte> AudioFile::Write(const AudioContent& audio)
{
	CheckFormat(audio.format);
	Check(!audio.source.empty(), "the source is empty");

	PacketWriter writer;
	writer.Write(audio.format.channelCount);
	writer.Write(audio.format.sampleRate);
	writer.Write(audio.format.frameCount);
	writer.Write(static_cast<std::uint64_t>(audio.source.size()));
	writer.WriteBytes(audio.source);

	return writer.TakeData();
}

AudioContent AudioFile::Read(std::span<const std::byte> content)
{
	Check(content.size() >= headerSize, "it is too short");

	AudioContent audio;
	audio.format = ReadHeader(content.first(headerSize), content.size());

	const std::span<const std::byte> source = content.subspan(headerSize);
	audio.source.assign(source.begin(), source.end());

	return audio;
}

AudioContent AudioFile::Load(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return Read(library.Load(library.Require(path, AssetType::Audio), AssetType::Audio, version));
}

AudioSourceLocation AudioFile::Locate(const std::filesystem::path& importedFile)
{
	const AssetFile::ContentRange content = AssetFile::FindContent(importedFile, AssetType::Audio, version);

	Check(content.size >= headerSize, "it is too short");

	std::array<std::byte, headerSize> header;
	AssetFile::Section section(importedFile, content.offset, content.size);

	Check(section.Read(header) == header.size(), "it could not be read");

	AudioSourceLocation location;
	location.format = ReadHeader(header, content.size);
	location.offset = content.offset + headerSize;
	location.size = content.size - headerSize;

	return location;
}
