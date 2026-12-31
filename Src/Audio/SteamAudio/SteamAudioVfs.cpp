#include "SteamAudioVfs.h"
#include "Assets/AssetFile.h"
#include "Assets/AudioFile.h"

#include <memory>

// called on the job thread of miniaudio, so nothing may throw out of these
namespace
{
	AssetFile::Section& GetSection(ma_vfs_file file) noexcept
	{
		return *static_cast<AssetFile::Section*>(file);
	}

	ma_result OnOpen(ma_vfs*, const char* pFilePath, ma_uint32 openMode, ma_vfs_file* pFile) noexcept
	{
		if (pFilePath == nullptr || pFile == nullptr || openMode != MA_OPEN_MODE_READ)
			return MA_INVALID_ARGS;

		try
		{
			// the name is UTF-8, see MakeName
			const std::filesystem::path path(reinterpret_cast<const char8_t*>(pFilePath));
			const AudioSourceLocation location = AudioFile::Locate(path);

			*pFile = std::make_unique<AssetFile::Section>(path, location.offset, location.size).release();
		}
		catch (...)
		{
			return MA_ERROR;
		}

		return MA_SUCCESS;
	}

	ma_result OnClose(ma_vfs*, ma_vfs_file file) noexcept
	{
		delete &GetSection(file);

		return MA_SUCCESS;
	}

	ma_result OnRead(ma_vfs*, ma_vfs_file file, void* pDestination, size_t size, size_t* pBytesRead) noexcept
	{
		const size_t readCount = GetSection(file).Read({ static_cast<std::byte*>(pDestination), size });

		if (pBytesRead != nullptr)
			*pBytesRead = readCount;

		// the Vorbis decoder of miniaudio would ask forever if the end was a success
		return readCount == 0 && size > 0 ? MA_AT_END : MA_SUCCESS;
	}

	ma_result OnSeek(ma_vfs*, ma_vfs_file file, ma_int64 offset, ma_seek_origin origin) noexcept
	{
		AssetFile::Section& section = GetSection(file);

		const std::uint64_t base = origin == ma_seek_origin_current ? section.Tell()
			: origin == ma_seek_origin_end ? section.GetSize()
			: 0;

		const ma_int64 position = static_cast<ma_int64>(base) + offset;

		return position >= 0 && section.Seek(static_cast<std::uint64_t>(position)) ? MA_SUCCESS : MA_BAD_SEEK;
	}

	ma_result OnTell(ma_vfs*, ma_vfs_file file, ma_int64* pCursor) noexcept
	{
		*pCursor = static_cast<ma_int64>(GetSection(file).Tell());

		return MA_SUCCESS;
	}

	ma_result OnInfo(ma_vfs*, ma_vfs_file file, ma_file_info* pInfo) noexcept
	{
		pInfo->sizeInBytes = GetSection(file).GetSize();

		return MA_SUCCESS;
	}
}

ma_vfs* SteamAudioVfs::Get()
{
	// miniaudio takes a pointer to the callbacks, which it doesn't change
	static ma_vfs_callbacks callbacks = { OnOpen, nullptr, OnClose, OnRead, nullptr, OnSeek, OnTell, OnInfo };

	return &callbacks;
}

std::string SteamAudioVfs::MakeName(const std::filesystem::path& importedFile)
{
	// UTF-8, so that every path fits into the chars which miniaudio passes on
	const std::u8string name = importedFile.u8string();

	return std::string(name.begin(), name.end());
}
