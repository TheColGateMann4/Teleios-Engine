#include "AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "Networking/PacketReader.h"

#include <process.h>

#include <atomic>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
	constexpr std::uint64_t prime1 = 0x9E3779B185EBCA87ull;
	constexpr std::uint64_t prime2 = 0xC2B2AE3D27D4EB4Full;
	constexpr std::uint64_t prime3 = 0x165667B19E3779F9ull;
	constexpr std::uint64_t prime4 = 0x85EBCA77C2B2AE63ull;
	constexpr std::uint64_t prime5 = 0x27D4EB2F165667C5ull;

	template<class T>
	T ReadValue(const std::byte* data)
	{
		T value;
		std::memcpy(&value, data, sizeof(T));
		return value;
	}

	std::uint64_t Round(std::uint64_t accumulator, std::uint64_t input)
	{
		return std::rotl(accumulator + input * prime2, 31) * prime1;
	}

	std::uint64_t MergeRound(std::uint64_t hash, std::uint64_t accumulator)
	{
		return (hash ^ Round(0, accumulator)) * prime1 + prime4;
	}
}

std::uint64_t AssetFile::Hash(std::span<const std::byte> data)
{
	const std::byte* current = data.data();
	size_t remaining = data.size();
	std::uint64_t hash = prime5;

	// four lanes of 8 bytes
	if (remaining >= 32)
	{
		std::uint64_t lanes[4] = { prime1 + prime2, prime2, 0, 0 - prime1 };

		for (; remaining >= 32; remaining -= 32)
			for (std::uint64_t& lane : lanes)
			{
				lane = Round(lane, ReadValue<std::uint64_t>(current));
				current += 8;
			}

		hash = std::rotl(lanes[0], 1) + std::rotl(lanes[1], 7) + std::rotl(lanes[2], 12) + std::rotl(lanes[3], 18);

		for (const std::uint64_t lane : lanes)
			hash = MergeRound(hash, lane);
	}

	hash += data.size();

	for (; remaining >= 8; remaining -= 8, current += 8)
		hash = std::rotl(hash ^ Round(0, ReadValue<std::uint64_t>(current)), 27) * prime1 + prime4;

	if (remaining >= 4)
	{
		hash = std::rotl(hash ^ (ReadValue<std::uint32_t>(current) * prime1), 23) * prime2 + prime3;
		remaining -= 4;
		current += 4;
	}

	for (; remaining > 0; remaining--, current++)
		hash = std::rotl(hash ^ (static_cast<std::uint64_t>(*current) * prime5), 11) * prime1;

	hash = (hash ^ (hash >> 33)) * prime2;
	hash = (hash ^ (hash >> 29)) * prime3;

	return hash ^ (hash >> 32);
}

void AssetFile::Write(const std::filesystem::path& path, AssetType type, std::uint32_t typeVersion, std::span<const std::byte> content)
{
	PacketWriter header;
	header.Write(magicNumber);
	header.Write(containerVersion);
	header.Write(type);
	header.Write(typeVersion);
	header.Write(static_cast<std::uint64_t>(content.size()));
	header.Write(Hash(content));

	WriteAtomically(path, header.GetData(), content);
}

namespace
{
	void Fail(const std::filesystem::path& path, const std::string& reason)
	{
		THROW_INTERNAL_ERROR(std::format("{}: {}", path.string(), reason).c_str());
	}

	struct Header
	{
		std::uint64_t size = 0; // of the content
		std::uint64_t hash = 0;
	};

	// leaves the file at the start of the content
	Header ReadHeader(std::ifstream& file, const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion)
	{
		if (!file)
			Fail(path, "file is missing or can't be opened");

		const std::streamoff fileSize = file.seekg(0, std::ios::end).tellg();

		if (fileSize < static_cast<std::streamoff>(AssetFile::headerSize))
			Fail(path, "file is too short");

		std::array<std::byte, AssetFile::headerSize> headerBytes;
		file.seekg(0);
		file.read(reinterpret_cast<char*>(headerBytes.data()), static_cast<std::streamsize>(headerBytes.size()));

		if (!file)
			Fail(path, "file could not be read");

		PacketReader header(headerBytes);

		if (header.Read<std::uint32_t>() != AssetFile::magicNumber)
			Fail(path, "not an imported file");

		if (const std::uint32_t version = header.Read<std::uint32_t>(); version != AssetFile::containerVersion)
			Fail(path, std::format("has container version {} instead of {}, import it again", version, AssetFile::containerVersion));

		if (const AssetType type = header.Read<AssetType>(); type != expectedType)
			Fail(path, std::format("has asset type {} instead of {}", static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(expectedType)));

		if (const std::uint32_t version = header.Read<std::uint32_t>(); version != expectedTypeVersion)
			Fail(path, std::format("has type version {} instead of {}, import it again", version, expectedTypeVersion));

		Header result;
		result.size = header.Read<std::uint64_t>();
		result.hash = header.Read<std::uint64_t>();

		// compared before the content is allocated, the size may be damaged
		if (result.size != static_cast<std::uint64_t>(fileSize) - AssetFile::headerSize)
			Fail(path, "size of the content doesn't fit the size of the file");

		return result;
	}
}

std::vector<std::byte> AssetFile::Read(const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion)
{
	std::ifstream file(path, std::ios::binary);
	const Header header = ReadHeader(file, path, expectedType, expectedTypeVersion);

	std::vector<std::byte> content(static_cast<size_t>(header.size));
	file.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));

	if (!file)
		Fail(path, "file could not be read");

	if (Hash(content) != header.hash)
		Fail(path, "content is damaged, its hash is wrong");

	return content;
}

AssetFile::ContentRange AssetFile::FindContent(const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion)
{
	std::ifstream file(path, std::ios::binary);
	const Header header = ReadHeader(file, path, expectedType, expectedTypeVersion);

	return { headerSize, header.size };
}

AssetFile::Section::Section(const std::filesystem::path& path, std::uint64_t offset, std::uint64_t size)
	:
	m_file(path, std::ios::binary),
	m_offset(offset),
	m_size(size)
{
	if (!m_file)
		Fail(path, "file is missing or can't be opened");

	const std::streamoff fileSize = m_file.seekg(0, std::ios::end).tellg();

	if (fileSize < 0 || offset > static_cast<std::uint64_t>(fileSize) || size > static_cast<std::uint64_t>(fileSize) - offset)
		Fail(path, "file is shorter than the part of it which is wanted");

	m_file.seekg(static_cast<std::streamoff>(offset));
}

size_t AssetFile::Section::Read(std::span<std::byte> destination) noexcept
{
	const size_t count = static_cast<size_t>(std::min<std::uint64_t>(destination.size(), m_size - m_position));

	if (count == 0)
		return 0;

	m_file.read(reinterpret_cast<char*>(destination.data()), static_cast<std::streamsize>(count));
	const size_t readCount = static_cast<size_t>(m_file.gcount());
	m_file.clear();

	m_position += readCount;

	return readCount;
}

bool AssetFile::Section::Seek(std::uint64_t position) noexcept
{
	if (position > m_size || !m_file.seekg(static_cast<std::streamoff>(m_offset + position)))
	{
		m_file.clear();
		return false;
	}

	m_position = position;

	return true;
}

std::uint64_t AssetFile::Section::Tell() const noexcept
{
	return m_position;
}

std::uint64_t AssetFile::Section::GetSize() const noexcept
{
	return m_size;
}

void AssetFile::WriteAtomically(const std::filesystem::path& path, std::span<const std::byte> data, std::span<const std::byte> moreData)
{
	static std::atomic<unsigned int> counter = 0;

	std::filesystem::path temporaryPath = path;
	temporaryPath += L"." + std::to_wstring(_getpid()) + L"." + std::to_wstring(counter++) + L".tmp";

	std::error_code error;

	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path(), error);

	bool isWritten = false;
	{
		std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
		file.write(reinterpret_cast<const char*>(moreData.data()), static_cast<std::streamsize>(moreData.size()));
		file.close();

		isWritten = !file.fail();
	}

	if (isWritten)
		std::filesystem::rename(temporaryPath, path, error);

	if (!isWritten || error)
	{
		std::error_code removeError;
		std::filesystem::remove(temporaryPath, removeError);

		THROW_INTERNAL_ERROR(("Could not write " + path.string()).c_str());
	}
}

std::optional<std::string> AssetFile::ReadText(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);

	if (!file)
		return std::nullopt;

	std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

	if (file.bad())
		return std::nullopt;

	return text;
}
