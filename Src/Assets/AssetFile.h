#pragma once
#include "Assets/AssetTypes.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <vector>

// container of every imported file: magic number, version of the container, type, version of the type,
// size and hash of the content, then the content
namespace AssetFile
{
	constexpr std::uint32_t magicNumber = 0x46534154; // "TASF" in the file
	constexpr std::uint32_t containerVersion = 1;
	constexpr size_t headerSize = 32;

	// XXH64 with seed 0
	std::uint64_t Hash(std::span<const std::byte> data);

	// writes beside the file and renames, so that a file is never there half written. Creates missing folders
	void Write(const std::filesystem::path& path, AssetType type, std::uint32_t typeVersion, std::span<const std::byte> content);

	// the content. Throws with the file name and the reason if the file doesn't fit
	std::vector<std::byte> Read(const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion);

	// where the content is in the file
	struct ContentRange
	{
		std::uint64_t offset = 0;
		std::uint64_t size = 0;
	};

	// like Read, but only the header and the size are checked: nothing of the content is read or hashed
	ContentRange FindContent(const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion);

	// reads a part of a file without loading it. Positions are relative to the part, which is all that can be reached.
	// Only the constructor throws, so it can be used on threads of libraries
	class Section
	{
	public:
		// throws if the file can't be opened or ends before the part does
		Section(const std::filesystem::path& path, std::uint64_t offset, std::uint64_t size);

	public:
		// less than asked for at the end of the part
		size_t Read(std::span<std::byte> destination) noexcept;

		// false for a position outside of the part, the current one stays then. The end is inside of it
		bool Seek(std::uint64_t position) noexcept;

		std::uint64_t Tell() const noexcept;
		std::uint64_t GetSize() const noexcept;

	private:
		std::ifstream m_file;
		std::uint64_t m_offset = 0;
		std::uint64_t m_size = 0;
		std::uint64_t m_position = 0;
	};

	// the same way of writing for any file, the second part follows the first
	void WriteAtomically(const std::filesystem::path& path, std::span<const std::byte> data, std::span<const std::byte> moreData = {});

	// nothing if the file can't be read
	std::optional<std::string> ReadText(const std::filesystem::path& path);
}
