#include "AssetLibrary.h"
#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"

#include <atomic>
#include <format>
#include <mutex>

namespace
{
	std::mutex sharedMutex;
	std::vector<std::unique_ptr<const AssetLibrary>> openedLibraries; // the last one is the shared one
	std::atomic<const AssetLibrary*> sharedLibrary = nullptr;

	// the key of the path without "." and "..", as far as they don't lead out of it
	std::string GetLookupKey(std::string_view path)
	{
		const std::string key = GetAssetPathKey(path);
		std::vector<std::string_view> parts;

		for (size_t begin = 0; begin <= key.size();)
		{
			const size_t end = std::min(key.find('/', begin), key.size());
			const std::string_view part = std::string_view(key).substr(begin, end - begin);
			begin = end + 1;

			if (part == ".." && !parts.empty() && parts.back() != "..")
				parts.pop_back();
			else if (part != "." && !part.empty())
				parts.push_back(part);
		}

		std::string result;

		for (const std::string_view part : parts)
		{
			if (!result.empty())
				result += '/';

			result += part;
		}

		return result;
	}
}

AssetLibrary::AssetLibrary(std::filesystem::path contentFolder)
	:
	m_contentFolder(std::move(contentFolder))
{
	for (AssetInfo& info : AssetIndex::Load(m_contentFolder))
	{
		const AssetId id = info.id;

		THROW_INTERNAL_ERROR_IF(("Index has an asset twice: " + info.path).c_str(),
			!m_ids.emplace(std::tuple(GetLookupKey(info.path), info.type, info.settings), id).second);
		THROW_INTERNAL_ERROR_IF(("Index has an id twice: " + id.ToString()).c_str(), !m_assets.emplace(id, std::move(info)).second);
	}
}

const AssetLibrary& AssetLibrary::GetShared()
{
	if (const AssetLibrary* library = sharedLibrary.load())
		return *library;

	const std::lock_guard lock(sharedMutex);

	// tried again next time if it throws
	if (sharedLibrary.load() == nullptr)
	{
		openedLibraries.push_back(std::make_unique<const AssetLibrary>(ContentPaths::GetContentFolder()));
		sharedLibrary = openedLibraries.back().get();
	}

	return *sharedLibrary.load();
}

void AssetLibrary::ReopenShared()
{
	std::unique_ptr<const AssetLibrary> library = std::make_unique<const AssetLibrary>(ContentPaths::GetContentFolder());

	const std::lock_guard lock(sharedMutex);

	openedLibraries.push_back(std::move(library));
	sharedLibrary = openedLibraries.back().get();
}

AssetId AssetLibrary::Find(std::string_view path, AssetType type, const AssetSettings& settings) const
{
	const auto found = m_ids.find(std::tuple(GetLookupKey(path), type, settings));

	return found == m_ids.end() ? AssetId() : found->second;
}

AssetId AssetLibrary::Require(std::string_view path, AssetType type, const AssetSettings& settings) const
{
	const AssetId id = Find(path, type, settings);

	if (!id.IsValid())
	{
		std::string command = "\"" + std::string(path) + "\"";

		for (const auto& [name, value] : settings)
			command += " " + name + "=" + value;

		THROW_INTERNAL_ERROR(std::format("The {} {} is not imported. Add it with: AssetImporter add {}", GetAssetTypeName(type), path, command).c_str());
	}

	return id;
}

const AssetInfo* AssetLibrary::GetInfo(AssetId id) const
{
	const auto found = m_assets.find(id);

	return found == m_assets.end() ? nullptr : &found->second;
}

std::filesystem::path AssetLibrary::GetFilePath(AssetId id, AssetType type) const
{
	const AssetInfo* info = GetInfo(id);

	THROW_INTERNAL_ERROR_IF(std::format("There is no asset with id {}", id.ToString()).c_str(), info == nullptr);
	THROW_INTERNAL_ERROR_IF(std::format("Asset {} is a {}, not a {}", info->path, GetAssetTypeName(info->type), GetAssetTypeName(type)).c_str(), info->type != type);

	return m_contentFolder / info->fileName;
}

std::vector<std::byte> AssetLibrary::Load(AssetId id, AssetType type, std::uint32_t typeVersion) const
{
	return AssetFile::Read(GetFilePath(id, type), type, typeVersion);
}
