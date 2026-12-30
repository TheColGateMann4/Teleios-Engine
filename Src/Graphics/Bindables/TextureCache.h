#pragma once

#include <chrono>
#include <filesystem>
#include <string>

// file handling of the processed texture cache. Safe to use from several processes at once
class TextureCache
{
public:
	// the name carries everything that makes an entry valid, so an existing entry is never outdated
	static std::filesystem::path GetEntryPath(const std::filesystem::path& cacheFolder, const std::filesystem::path& sourcePath, const std::string& settings);

	// unique file next to the entry, to be written first and then committed
	static std::filesystem::path GetTemporaryPath(const std::filesystem::path& entryPath);

	// moves the temporary file over the entry and removes outdated entries of it. Returns false if there is no entry afterwards
	static bool Commit(const std::filesystem::path& temporaryPath, const std::filesystem::path& entryPath);

	// remembers that the entry is still in use. Its time says nothing about its validity
	static void MarkUsed(const std::filesystem::path& entryPath);

	// removes entries which were not used for maxAge, and temporary files left by crashes
	static void RemoveUnused(const std::filesystem::path& cacheFolder, std::chrono::hours maxAge);

private:
	static void RemoveOutdatedEntries(const std::filesystem::path& entryPath);
};
