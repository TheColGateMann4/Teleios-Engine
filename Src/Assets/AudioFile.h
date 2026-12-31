#pragma once
#include "Assets/AssetTypes.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

// facts about a sound, stored so that nothing has to decode it to know them
struct AudioFormat
{
	std::uint32_t channelCount = 0;
	std::uint32_t sampleRate = 0;
	std::uint64_t frameCount = 0; // at this rate
};

// an imported sound
struct AudioContent
{
	AudioFormat format;
	std::vector<std::byte> source; // the bytes of the source file, unchanged
};

// where the source is in an imported file
struct AudioSourceLocation
{
	AudioFormat format;
	std::uint64_t offset = 0;
	std::uint64_t size = 0;
};

// content of an imported audio file. Needs no audio library
namespace AudioFile
{
	// of the layout, raise it when the content changes
	constexpr std::uint32_t version = 1;

	constexpr std::uint32_t maxChannelCount = 8;
	constexpr std::uint32_t minSampleRate = 1000;
	constexpr std::uint32_t maxSampleRate = 384000;

	// channels, rate, length in frames and size of the source, before its bytes
	constexpr size_t headerSize = 24;

	std::vector<std::byte> Write(const AudioContent& audio);

	// throws with the reason for data which is damaged
	AudioContent Read(std::span<const std::byte> content);

	// the imported sound of a source path, from the shared library. Throws if it wasn't imported
	AudioContent Load(std::string_view path);

	// for reading the source from an imported file piece by piece: checks the headers, but not the hash
	AudioSourceLocation Locate(const std::filesystem::path& importedFile);
}
