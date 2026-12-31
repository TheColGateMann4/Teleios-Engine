#pragma once
#include "Assets/AssetIndex.h"

#include <cstddef>
#include <map>
#include <tuple>
#include <unordered_map>

// the imported files of a content folder. Constant once it is opened, so every thread may use it without a lock
class AssetLibrary
{
public:
	// reads the index, throws if the assets were not imported
	explicit AssetLibrary(std::filesystem::path contentFolder);

public:
	// no asset (an invalid id) if there is none with exactly this type and these settings
	AssetId Find(std::string_view path, AssetType type, const AssetSettings& settings = {}) const;

	// nullptr if there is none
	const AssetInfo* GetInfo(AssetId id) const;

	// content of the imported file
	std::vector<std::byte> Load(AssetId id, AssetType type, std::uint32_t typeVersion) const;

private:
	std::filesystem::path m_contentFolder;
	std::unordered_map<AssetId, AssetInfo> m_assets;
	std::map<std::tuple<std::string, AssetType, AssetSettings>, AssetId> m_ids; // by the key of the path
};
