#pragma once
#include <dxgiformat.h>

#include <optional>
#include <string>

// reading and processing of textures on the CPU. Needs no Graphics or device and can be used from several threads at once

namespace DirectX
{
	class ScratchImage;
};

enum class TextureType : int
{
	texture_none = -1,
	texture_albedo,
	texture_normal,
	texture_metalness_roughness,
	texture_metalness,
	texture_roughness,
	texture_specular,
	texture_glosiness,
	texture_reflectivity,
	texture_ambient,
	texture_opacity,

	texture_types_num
};

enum TextureFlags
{
	None = 0,
	NoMipMapping = 1 << 0,
	NoCompression = 1 << 1
};

enum class TextureSourceType
{
	WIC,
	TGA,
	HDR,
	DDS
};

struct TextureSettings
{
	bool srgb = false;
	bool mips = true;
	bool compression = true;
	bool alphaMatters = false;
};

// what is known about a texture before its pixels are read
struct TextureInfo
{
	size_t width = 0;
	size_t height = 0;
	unsigned int mipLevels = 1;
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // of the processed texture
	DXGI_FORMAT originalFormat = DXGI_FORMAT_UNKNOWN; // before compression
	bool isAlphaOpaque = false;
	bool compressWithAlpha = false;
	std::optional<std::wstring> handMadeImagePath; // dds beside the source, used instead of it
};

// makes sure the thread has COM, which WIC needs, and leaves it as it was
class ComScope
{
public:
	ComScope();
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;
	~ComScope();

private:
	bool m_initialized = false;
};

namespace TextureProcessor
{
	TextureSettings MakeSettings(TextureType type, int flags = TextureFlags::None);

	// throws if the extension is not known
	TextureSourceType GetSourceType(const std::string& path);

	// paths are used as they are given
	TextureInfo ReadInfo(const std::string& path, const TextureSettings& settings);

	// loads the image, makes mips and compresses it. info has to come from ReadInfo with the same path and settings
	// parallelCompression uses all processors, which jobs should not do
	// the format of the image may miss sRGB, info.format has the one to use
	DirectX::ScratchImage Process(const std::string& path, const TextureSettings& settings, const TextureInfo& info, bool parallelCompression = true);

	// everything besides the source which makes a cache entry valid
	std::string GetCacheSettings(const TextureSettings& settings, const TextureInfo& info);

	unsigned int GetMipLevels(size_t textureWidth);

	bool IsSRGBTypeTexture(TextureType type);

	DXGI_FORMAT GetCorrectedFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetLinearFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetSRGBFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetCompressedFormat(DXGI_FORMAT format, bool withAlpha = false);
}
