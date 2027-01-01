#include "ShaderCache.h"
#include "Assets/AssetFile.h"
#include "Networking/PacketReader.h"

#include <process.h>

#include <atomic>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
	constexpr std::uint32_t magic = 0x43485354; // "TSHC"

	std::optional<std::vector<std::byte>> ReadWholeFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary | std::ios::ate);

		if (!file)
			return {};

		const std::streamoff size = file.tellg();

		// a shader or its sources are far smaller
		if (size < 0 || size > 256 * 1024 * 1024)
			return {};

		std::vector<std::byte> data(static_cast<size_t>(size));
		file.seekg(0);

		if (size > 0 && !file.read(reinterpret_cast<char*>(data.data()), size))
			return {};

		return data;
	}

	void WriteBlock(PacketWriter& writer, std::span<const std::byte> block)
	{
		writer.Write(static_cast<std::uint32_t>(block.size()));
		writer.WriteBytes(block);
	}

	std::vector<std::byte> ReadBlock(PacketReader& reader)
	{
		const std::uint32_t size = reader.ReadCount(1);
		const std::span<const std::byte> block = reader.ReadBytes(size);

		return std::vector<std::byte>(block.begin(), block.end());
	}

	std::span<const std::byte> AsBytes(std::string_view text)
	{
		return std::as_bytes(std::span(text.data(), text.size()));
	}
}

ShaderCache::ShaderCache(std::filesystem::path folder)
	:
	m_folder(std::move(folder))
{

}

std::optional<std::uint64_t> ShaderCache::HashFile(const std::filesystem::path& path)
{
	const std::optional<std::vector<std::byte>> data = ReadWholeFile(path);

	if (!data)
		return {};

	return AssetFile::Hash(*data);
}

std::filesystem::path ShaderCache::GetFilePath(std::wstring_view name, std::string_view key) const
{
	std::filesystem::path path = m_folder / std::filesystem::path(name).stem();
	path += std::format("-{:016x}.shader", AssetFile::Hash(AsBytes(key)));

	return path;
}

std::optional<ShaderCacheEntry> ShaderCache::Load(std::wstring_view name, std::string_view key) const
{
	const std::optional<std::vector<std::byte>> file = ReadWholeFile(GetFilePath(name, key));

	if (!file || file->size() < sizeof(std::uint64_t))
		return {};

	// the file ends with the hash of all before it
	const std::span<const std::byte> content = std::span(*file).first(file->size() - sizeof(std::uint64_t));

	PacketReader end(std::span(*file).last(sizeof(std::uint64_t)));

	if (end.Read<std::uint64_t>() != AssetFile::Hash(content))
		return {};

	PacketReader reader(content);

	if (reader.Read<std::uint32_t>() != magic || reader.Read<std::uint32_t>() != version || reader.ReadString() != key)
		return {};

	ShaderCacheEntry entry;

	const std::uint32_t sourceCount = reader.ReadCount(sizeof(std::uint32_t) + sizeof(std::uint64_t));

	for (std::uint32_t i = 0; i < sourceCount; i++)
	{
		const std::vector<std::byte> path = ReadBlock(reader);

		ShaderCacheSource source;
		source.path.assign(reinterpret_cast<const wchar_t*>(path.data()), path.size() / sizeof(wchar_t));
		source.hash = reader.Read<std::uint64_t>();

		entry.sources.push_back(std::move(source));
	}

	entry.bytecode = ReadBlock(reader);
	entry.reflection = ReadBlock(reader);
	entry.debugData = ReadBlock(reader);

	if (!reader.IsValid() || !reader.IsAtEnd() || entry.bytecode.empty() || entry.sources.empty())
		return {};

	for (const ShaderCacheSource& source : entry.sources)
		if (HashFile(source.path) != source.hash)
			return {};

	return entry;
}

bool ShaderCache::Store(std::wstring_view name, std::string_view key, const ShaderCacheEntry& entry) const
{
	PacketWriter writer;
	writer.Write(magic);
	writer.Write(version);
	writer.WriteString(key);
	writer.Write(static_cast<std::uint32_t>(entry.sources.size()));

	for (const ShaderCacheSource& source : entry.sources)
	{
		WriteBlock(writer, std::as_bytes(std::span(source.path.data(), source.path.size())));
		writer.Write(source.hash);
	}

	WriteBlock(writer, entry.bytecode);
	WriteBlock(writer, entry.reflection);
	WriteBlock(writer, entry.debugData);

	writer.Write(AssetFile::Hash(writer.GetData()));

	std::error_code error;
	std::filesystem::create_directories(m_folder, error);

	if (error)
		return false;

	// written beside it and renamed, so nobody reads half a file. The name is used by nobody else
	static std::atomic<unsigned int> counter = 0;

	const std::filesystem::path path = GetFilePath(name, key);
	std::filesystem::path temporary = path;
	temporary += std::format(".{}-{}.tmp", _getpid(), counter++);

	{
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);

		file.write(reinterpret_cast<const char*>(writer.GetData().data()), static_cast<std::streamsize>(writer.GetData().size()));
		file.close();

		if (!file)
		{
			std::filesystem::remove(temporary, error);
			return false;
		}
	}

	// fails while another program reads the old file
	std::filesystem::rename(temporary, path, error);

	if (error)
	{
		std::filesystem::remove(temporary, error);
		return false;
	}

	return true;
}
