#pragma once
#include "Assets/AssetIndex.h"

#include <cstddef>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>

// the imported files of a content folder. Constant once it is opened, so every thread may use it without a lock
class AssetLibrary
{
public:
	// reads the index, throws if the assets were not imported
	explicit AssetLibrary(std::filesystem::path contentFolder);

public:
	// the library of ContentPaths::GetContentFolder(), opened when it is first used. Throws if the assets were not imported
	static const AssetLibrary& GetShared();

	// reads the index of the content folder again, after an import: GetShared gives the new library from then on. Older
	// ones are kept until the program ends, so references to them stay good. Throws without an index, the old one stays
	static void ReopenShared();

public:
	// no asset (an invalid id) if there is none with exactly this type and these settings.
	// Slashes, the case of ASCII letters and "." and ".." in the path don't matter
	AssetId Find(std::string_view path, AssetType type, const AssetSettings& settings = {}) const;

	// like Find, but throws with the path, the settings and how to import it if there is none
	AssetId Require(std::string_view path, AssetType type, const AssetSettings& settings = {}) const;

	// nullptr if there is none
	const AssetInfo* GetInfo(AssetId id) const;

	// the imported file, throws if there is no asset with this id and type
	std::filesystem::path GetFilePath(AssetId id, AssetType type) const;

	// content of the imported file
	std::vector<std::byte> Load(AssetId id, AssetType type, std::uint32_t typeVersion) const;

private:
	std::filesystem::path m_contentFolder;
	std::unordered_map<AssetId, AssetInfo> m_assets;
	std::map<std::tuple<std::string, AssetType, AssetSettings>, AssetId> m_ids; // by the key of the path
};
