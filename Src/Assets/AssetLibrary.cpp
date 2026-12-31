#include "AssetLibrary.h"
#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"

#include <format>

AssetLibrary::AssetLibrary(std::filesystem::path contentFolder)
	:
	m_contentFolder(std::move(contentFolder))
{
	for (AssetInfo& info : AssetIndex::Load(m_contentFolder))
	{
		const AssetId id = info.id;

		THROW_INTERNAL_ERROR_IF(("Index has an asset twice: " + info.path).c_str(),
			!m_ids.emplace(std::tuple(GetAssetPathKey(info.path), info.type, info.settings), id).second);
		THROW_INTERNAL_ERROR_IF(("Index has an id twice: " + id.ToString()).c_str(), !m_assets.emplace(id, std::move(info)).second);
	}
}

AssetId AssetLibrary::Find(std::string_view path, AssetType type, const AssetSettings& settings) const
{
	const auto found = m_ids.find(std::tuple(GetAssetPathKey(path), type, settings));

	return found == m_ids.end() ? AssetId() : found->second;
}

const AssetInfo* AssetLibrary::GetInfo(AssetId id) const
{
	const auto found = m_assets.find(id);

	return found == m_assets.end() ? nullptr : &found->second;
}

std::vector<std::byte> AssetLibrary::Load(AssetId id, AssetType type, std::uint32_t typeVersion) const
{
	const AssetInfo* info = GetInfo(id);

	THROW_INTERNAL_ERROR_IF(std::format("There is no asset with id {}", id.ToString()).c_str(), info == nullptr);
	THROW_INTERNAL_ERROR_IF(std::format("Asset {} is a {}, not a {}", info->path, GetAssetTypeName(info->type), GetAssetTypeName(type)).c_str(), info->type != type);

	return AssetFile::Read(m_contentFolder / info->fileName, type, typeVersion);
}
