#include "TextureCache.h"
#include "Macros/ErrorMacros.h"

#include <process.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
	// raise it when mip, compression or format logic changes
	constexpr std::uint32_t processingVersion = 1;

	constexpr size_t hashLength = 16;
	const wchar_t* const entryExtension = L".dds";
	const wchar_t* const temporaryExtension = L".tmp";

	// entries are marked at most this often, and older temporary files can't be in use anymore
	constexpr std::chrono::hours oneDay = std::chrono::hours(24);

	// FNV-1a, since the result has to be the same in every build
	std::uint64_t Hash(const void* data, size_t size, std::uint64_t hash = 0xcbf29ce484222325ull)
	{
		const unsigned char* bytes = static_cast<const unsigned char*>(data);

		for (size_t i = 0; i < size; i++)
		{
			hash ^= bytes[i];
			hash *= 0x100000001b3ull;
		}

		return hash;
	}

	std::wstring ToHex(std::uint64_t value)
	{
		wchar_t buffer[hashLength + 1] = {};
		swprintf_s(buffer, L"%016llx", static_cast<unsigned long long>(value));
		return buffer;
	}

	// cuts "<separator><part>" off the end of name, if part is made of the wanted characters
	bool CutPart(std::wstring_view& name, size_t length, int (*isWanted)(wint_t))
	{
		const size_t separator = name.rfind(L'.');

		if (separator == std::wstring_view::npos || separator == 0)
			return false;

		const std::wstring_view part = name.substr(separator + 1);

		if (part.empty() || (length != 0 && part.size() != length))
			return false;

		if (!std::all_of(part.begin(), part.end(), [isWanted](wchar_t c) { return isWanted(c) != 0; }))
			return false;

		name = name.substr(0, separator);
		return true;
	}

	// <name>.<identity hash>.<source hash>.dds
	bool IsEntryName(std::wstring_view name)
	{
		if (!name.ends_with(entryExtension))
			return false;

		name.remove_suffix(std::wcslen(entryExtension));

		return CutPart(name, hashLength, std::iswxdigit) && CutPart(name, hashLength, std::iswxdigit);
	}

	// <entry name>.<process id>.<counter>.tmp
	bool IsTemporaryName(std::wstring_view name)
	{
		if (!name.ends_with(temporaryExtension))
			return false;

		name.remove_suffix(std::wcslen(temporaryExtension));

		return CutPart(name, 0, std::iswdigit) && CutPart(name, 0, std::iswdigit) && IsEntryName(name);
	}
}

std::filesystem::path TextureCache::GetEntryPath(const std::filesystem::path& cacheFolder, const std::filesystem::path& sourcePath, const std::string& settings)
{
	THROW_INTERNAL_ERROR_IF("File does not exist", !std::filesystem::exists(sourcePath));
	THROW_INTERNAL_ERROR_IF("Path was not pointing to a file", !std::filesystem::is_regular_file(sourcePath));

	const std::filesystem::path normalizedPath = sourcePath.lexically_normal();

	std::uint64_t identityHash = 0;
	{
		const std::wstring path = normalizedPath.generic_wstring();

		identityHash = Hash(path.data(), path.size() * sizeof(wchar_t));
		identityHash = Hash(settings.data(), settings.size(), identityHash);
	}

	// content is not hashed, since that would mean reading every source at each start
	std::uint64_t sourceHash = 0;
	{
		const std::uint64_t size = std::filesystem::file_size(sourcePath);
		const std::int64_t writeTime = std::filesystem::last_write_time(sourcePath).time_since_epoch().count();

		sourceHash = Hash(&size, sizeof(size));
		sourceHash = Hash(&writeTime, sizeof(writeTime), sourceHash);
		sourceHash = Hash(&processingVersion, sizeof(processingVersion), sourceHash);
	}

	// keeping subfolders below "Models"
	std::filesystem::path subPath;
	{
		bool found = false;
		for (const auto& part : normalizedPath)
		{
			if (found)
				subPath /= part;

			if (part == L"Models")
				found = true;
		}

		if (!found)
			subPath = normalizedPath.filename();
	}

	std::filesystem::path entryPath = cacheFolder / subPath;
	entryPath += L"." + ToHex(identityHash) + L"." + ToHex(sourceHash) + entryExtension;

	return entryPath;
}

std::filesystem::path TextureCache::GetTemporaryPath(const std::filesystem::path& entryPath)
{
	static std::atomic<unsigned int> counter = 0;

	std::filesystem::path temporaryPath = entryPath;
	temporaryPath += L"." + std::to_wstring(_getpid()) + L"." + std::to_wstring(counter++) + temporaryExtension;

	return temporaryPath;
}

bool TextureCache::Commit(const std::filesystem::path& temporaryPath, const std::filesystem::path& entryPath)
{
	std::error_code error;

	std::filesystem::rename(temporaryPath, entryPath, error);

	if (error)
	{
		// another process may have put the entry there already, or may be reading it
		std::filesystem::remove(temporaryPath, error);

		if (!std::filesystem::exists(entryPath, error))
			return false;
	}

	RemoveOutdatedEntries(entryPath);

	return true;
}

void TextureCache::MarkUsed(const std::filesystem::path& entryPath)
{
	std::error_code error;

	const std::filesystem::file_time_type lastUsed = std::filesystem::last_write_time(entryPath, error);

	if (error)
		return;

	const std::filesystem::file_time_type now = std::filesystem::file_time_type::clock::now();

	if (now - lastUsed > oneDay)
		std::filesystem::last_write_time(entryPath, now, error);
}

void TextureCache::RemoveUnused(const std::filesystem::path& cacheFolder, std::chrono::hours maxAge)
{
	const std::filesystem::file_time_type now = std::filesystem::file_time_type::clock::now();

	// collected first, so that nothing is removed from a folder while it is iterated
	std::vector<std::filesystem::path> unusedFiles;
	{
		std::error_code error;

		for (std::filesystem::recursive_directory_iterator iterator(cacheFolder, error), end; !error && iterator != end; iterator.increment(error))
		{
			const std::wstring name = iterator->path().filename().wstring();
			const bool isEntry = IsEntryName(name);

			if (!isEntry && !IsTemporaryName(name))
				continue;

			std::error_code fileError;

			if (!iterator->is_regular_file(fileError))
				continue;

			const std::filesystem::file_time_type lastUsed = std::filesystem::last_write_time(iterator->path(), fileError);

			if (!fileError && now - lastUsed > (isEntry ? maxAge : oneDay))
				unusedFiles.push_back(iterator->path());
		}
	}

	for (const std::filesystem::path& file : unusedFiles)
	{
		std::error_code error;

		if (!std::filesystem::remove(file, error))
			continue;

		// removing fails on folders which are not empty, which ends the loop
		for (std::filesystem::path folder = file.parent_path(); folder != cacheFolder; folder = folder.parent_path())
			if (!std::filesystem::remove(folder, error))
				break;
	}
}

void TextureCache::RemoveOutdatedEntries(const std::filesystem::path& entryPath)
{
	const std::wstring entryName = entryPath.filename().wstring();
	const size_t suffixLength = hashLength + std::wcslen(entryExtension);

	if (entryName.size() <= suffixLength)
		return;

	// source file name and identity hash
	const std::wstring prefix = entryName.substr(0, entryName.size() - suffixLength);

	std::error_code error;

	for (std::filesystem::directory_iterator iterator(entryPath.parent_path(), error), end; !error && iterator != end; iterator.increment(error))
	{
		const std::wstring name = iterator->path().filename().wstring();

		if (name == entryName || name.size() != entryName.size() || !name.starts_with(prefix) || !name.ends_with(entryExtension))
			continue;

		const std::wstring_view hash = std::wstring_view(name).substr(prefix.size(), hashLength);
		const bool isHash = std::all_of(hash.begin(), hash.end(), [](wchar_t c) { return std::iswxdigit(c) != 0; });

		if (!isHash)
			continue;

		// fails while another process reads it, which is fine
		std::error_code removeError;
		std::filesystem::remove(iterator->path(), removeError);
	}
}
