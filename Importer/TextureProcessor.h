#pragma once
#include "Graphics/Bindables/TextureSettings.h"

#include <optional>
#include <string>

// reading and processing of textures on the CPU. Needs no Graphics or device and can be used from several threads at once

namespace DirectX
{
	class ScratchImage;
};

enum class TextureSourceType
{
	WIC,
	TGA,
	HDR,
	DDS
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
	std::optional<std::wstring> handMadeImagePath; // dds beside the source, used instead of it, or the source itself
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
	// throws if the extension is not known
	TextureSourceType GetSourceType(const std::string& path);

	// paths are used as they are given
	TextureInfo ReadInfo(const std::string& path, const TextureSettings& settings);

	// loads the image, makes mips and compresses it. info has to come from ReadInfo with the same path and settings
	// parallelCompression uses all processors, which jobs should not do
	// the format of the image may miss sRGB, info.format has the one to use
	DirectX::ScratchImage Process(const std::string& path, const TextureSettings& settings, const TextureInfo& info, bool parallelCompression = true);

	// as it is uploaded: the settings decide about sRGB, not the image
	DXGI_FORMAT GetFormatForUpload(DXGI_FORMAT format, const TextureSettings& settings);

	unsigned int GetMipLevels(size_t textureWidth);
}
