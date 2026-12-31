#pragma once
#include "Assets/AssetTypes.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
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

	// the same way of writing for any file, the second part follows the first
	void WriteAtomically(const std::filesystem::path& path, std::span<const std::byte> data, std::span<const std::byte> moreData = {});

	// nothing if the file can't be read
	std::optional<std::string> ReadText(const std::filesystem::path& path);
}
