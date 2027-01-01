#pragma once
#include "Includes/CppIncludes.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>

// a file a shader was compiled from, as it was then
struct ShaderCacheSource
{
	std::wstring path;
	std::uint64_t hash = 0;
};

// what the compiler made of a shader
struct ShaderCacheEntry
{
	std::vector<std::byte> bytecode;
	std::vector<std::byte> reflection;
	std::vector<std::byte> debugData; // the .pdb, only in Debug
	std::vector<ShaderCacheSource> sources; // the main file and all includes
};

// compiled shaders as files of one folder. Needs no Graphics, every thread and several programs may use one folder
class ShaderCache
{
public:
	// of the file layout, raise it when it changes
	static constexpr std::uint32_t version = 1;

	explicit ShaderCache(std::filesystem::path folder);

public:
	// nothing if there is no entry for the key, it is damaged, or one of its sources changed.
	// The name only makes the files readable, the key has to say everything which changes the result
	std::optional<ShaderCacheEntry> Load(std::wstring_view name, std::string_view key) const;

	// false if it could not be written, which only means that the shader is compiled again
	bool Store(std::wstring_view name, std::string_view key, const ShaderCacheEntry& entry) const;

	std::filesystem::path GetFilePath(std::wstring_view name, std::string_view key) const;

	// of the content of a file, nothing if it can't be read
	static std::optional<std::uint64_t> HashFile(const std::filesystem::path& path);

private:
	std::filesystem::path m_folder;
};
