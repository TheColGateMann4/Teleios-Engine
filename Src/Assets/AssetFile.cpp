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

std::vector<std::byte> AssetFile::Read(const std::filesystem::path& path, AssetType expectedType, std::uint32_t expectedTypeVersion)
{
	const auto fail = [&path](const std::string& reason)
		{
			THROW_INTERNAL_ERROR(std::format("{}: {}", path.string(), reason).c_str());
		};

	std::ifstream file(path, std::ios::binary | std::ios::ate);

	if (!file)
		fail("file is missing or can't be opened");

	const std::streamoff fileSize = file.tellg();

	if (fileSize < static_cast<std::streamoff>(headerSize))
		fail("file is too short");

	std::array<std::byte, headerSize> headerBytes;
	file.seekg(0);
	file.read(reinterpret_cast<char*>(headerBytes.data()), static_cast<std::streamsize>(headerBytes.size()));

	if (!file)
		fail("file could not be read");

	PacketReader header(headerBytes);

	if (header.Read<std::uint32_t>() != magicNumber)
		fail("not an imported file");

	if (const std::uint32_t version = header.Read<std::uint32_t>(); version != containerVersion)
		fail(std::format("has container version {} instead of {}, import it again", version, containerVersion));

	if (const AssetType type = header.Read<AssetType>(); type != expectedType)
		fail(std::format("has asset type {} instead of {}", static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(expectedType)));

	if (const std::uint32_t version = header.Read<std::uint32_t>(); version != expectedTypeVersion)
		fail(std::format("has type version {} instead of {}, import it again", version, expectedTypeVersion));

	const std::uint64_t size = header.Read<std::uint64_t>();
	const std::uint64_t hash = header.Read<std::uint64_t>();

	// compared before the content is allocated, the size may be damaged
	if (size != static_cast<std::uint64_t>(fileSize) - headerSize)
		fail("size of the content doesn't fit the size of the file");

	std::vector<std::byte> content(static_cast<size_t>(size));
	file.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));

	if (!file)
		fail("file could not be read");

	if (Hash(content) != hash)
		fail("content is damaged, its hash is wrong");

	return content;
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
