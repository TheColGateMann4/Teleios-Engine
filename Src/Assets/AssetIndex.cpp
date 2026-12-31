#include "AssetIndex.h"
#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/ObjectReader.h"

#include <algorithm>
#include <format>

namespace
{
	// the index as it is saved
	struct SavedSetting
	{
		std::string name;
		std::string value;
	};

	struct SavedAsset
	{
		std::uint64_t id = 0;
		std::uint32_t type = 0;
		std::string path;
		std::vector<SavedSetting> settings;
		std::string fileName;
		std::uint64_t size = 0;
	};

	struct SavedIndex
	{
		std::vector<SavedAsset> assets;
	};

	void Describe(TypeBuilder<SavedSetting>& type)
	{
		type.SetName("AssetIndexSetting");
		type.Field("name", &SavedSetting::name);
		type.Field("value", &SavedSetting::value);
	}

	void Describe(TypeBuilder<SavedAsset>& type)
	{
		type.SetName("AssetIndexEntry");
		type.Field("id", &SavedAsset::id);
		type.Field("type", &SavedAsset::type);
		type.Field("path", &SavedAsset::path);
		type.Field("settings", &SavedAsset::settings);
		type.Field("fileName", &SavedAsset::fileName);
		type.Field("size", &SavedAsset::size);
	}

	void Describe(TypeBuilder<SavedIndex>& type)
	{
		type.SetName("AssetIndex");
		type.Field("assets", &SavedIndex::assets);
	}
}

bool AssetIndex::IsValidFileName(std::string_view name)
{
	return !name.empty() && name != "." && name != ".." && name.find_first_of(std::string_view("/\\:\0", 4)) == std::string_view::npos;
}

void AssetIndex::Save(const std::filesystem::path& contentFolder, std::span<const AssetInfo> assets)
{
	SavedIndex index;
	index.assets.reserve(assets.size());

	for (const AssetInfo& info : assets)
	{
		THROW_INTERNAL_ERROR_IF(("Asset without id: " + info.path).c_str(), !info.id.IsValid());
		THROW_INTERNAL_ERROR_IF(("Asset with an unknown type: " + info.path).c_str(), GetAssetTypeName(info.type).empty());
		THROW_INTERNAL_ERROR_IF(("Wrong name of an imported file: " + info.fileName).c_str(), !IsValidFileName(info.fileName));

		SavedAsset asset;
		asset.id = info.id.GetValue();
		asset.type = static_cast<std::uint32_t>(info.type);
		asset.path = info.path;
		asset.fileName = info.fileName;
		asset.size = info.size;

		for (const auto& [name, value] : info.settings)
			asset.settings.push_back({ name, value });

		index.assets.push_back(std::move(asset));
	}

	// so that the same assets always give the same file
	std::sort(index.assets.begin(), index.assets.end(), [](const SavedAsset& left, const SavedAsset& right) { return left.id < right.id; });

	ObjectWriter writer;
	writer.Write(index);

	AssetFile::Write(contentFolder / fileName, containerType, version, writer.Finish());
}

std::vector<AssetInfo> AssetIndex::Load(const std::filesystem::path& contentFolder)
{
	const std::filesystem::path path = contentFolder / fileName;

	THROW_INTERNAL_ERROR_IF(std::format("{} is missing, the assets have to be imported", path.string()).c_str(), !std::filesystem::exists(path));

	const std::vector<std::byte> content = AssetFile::Read(path, containerType, version);

	ObjectReader reader(content);
	SavedIndex index;

	THROW_INTERNAL_ERROR_IF((path.string() + ": the index is damaged").c_str(), !reader.Read(index) || !reader.GetIssues().empty());

	std::vector<AssetInfo> assets;
	assets.reserve(index.assets.size());

	for (SavedAsset& asset : index.assets)
	{
		AssetInfo info;
		info.id = AssetId(asset.id);
		info.type = static_cast<AssetType>(asset.type);
		info.path = std::move(asset.path);
		info.fileName = std::move(asset.fileName);
		info.size = asset.size;

		for (SavedSetting& setting : asset.settings)
			info.settings.emplace(std::move(setting.name), std::move(setting.value));

		THROW_INTERNAL_ERROR_IF((path.string() + ": asset without id").c_str(), !info.id.IsValid());
		THROW_INTERNAL_ERROR_IF((path.string() + ": asset with an unknown type").c_str(), GetAssetTypeName(info.type).empty());
		THROW_INTERNAL_ERROR_IF(std::format("{}: file name {} leads out of the content folder", path.string(), info.fileName).c_str(), !IsValidFileName(info.fileName));

		assets.push_back(std::move(info));
	}

	return assets;
}
