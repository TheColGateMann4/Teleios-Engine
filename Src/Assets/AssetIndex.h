#pragma once
#include "Assets/AssetId.h"
#include "Assets/AssetTypes.h"

#include <filesystem>
#include <span>
#include <vector>

struct AssetInfo
{
	AssetId id;
	AssetType type = AssetType::Data;
	std::string path; // of the source, as in the asset list
	AssetSettings settings;
	std::string fileName; // of the imported file, inside the content folder
	std::uint64_t size = 0; // of that file in bytes
};

// which imported files a content folder holds
namespace AssetIndex
{
	constexpr const char* fileName = "AssetIndex.bin";

	// type of the index in its container. No asset type, so it is far from them
	constexpr AssetType containerType = static_cast<AssetType>(1000);
	constexpr std::uint32_t version = 1;

	// true for a name without folders, which can't lead out of the content folder
	bool IsValidFileName(std::string_view name);

	void Save(const std::filesystem::path& contentFolder, std::span<const AssetInfo> assets);

	std::vector<AssetInfo> Load(const std::filesystem::path& contentFolder);
}
