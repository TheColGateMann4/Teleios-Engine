#pragma once
#include "Assets/AssetId.h"
#include "Assets/AssetTypes.h"

#include <filesystem>
#include <vector>

struct AssetListEntry
{
	std::string path; // of the source, relative to the root, with forward slashes
	AssetId id;
	AssetType type = AssetType::Data;
	AssetSettings settings;
};

// the list of all assets, a text file which git can merge. One line for each asset with path, id, type and
// settings as name=value, separated by tabs. Sorted by path, so that lines added in different places don't collide
class AssetList
{
public:
	AssetList() = default;

	// name is what errors call the text
	static AssetList Parse(std::string_view text, const std::string& name = "Asset list");
	static AssetList Load(const std::filesystem::path& path);

public:
	std::string ToText() const;

	// false if the file had this content already, then it is not touched
	bool Save(const std::filesystem::path& path) const;

	// with a new id
	AssetId Add(std::string_view path, AssetType type, AssetSettings settings = {});
	void Add(AssetListEntry entry);

	// false if there is no such asset
	bool Remove(AssetId id);

	// nullptr if there is none. Valid until the list is changed
	const AssetListEntry* Find(std::string_view path, AssetType type, const AssetSettings& settings = {}) const;
	const AssetListEntry* Find(AssetId id) const;

	const std::vector<AssetListEntry>& GetEntries() const;

private:
	std::vector<std::string> m_header; // comments and empty lines before the first entry
	std::vector<AssetListEntry> m_entries; // sorted
};
