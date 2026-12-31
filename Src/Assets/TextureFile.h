#pragma once
#include "Assets/AssetTypes.h"
#include "Graphics/Bindables/TextureSettings.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// an imported texture
struct TextureContent
{
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // to use
	DXGI_FORMAT originalFormat = DXGI_FORMAT_UNKNOWN; // before compression
	bool isAlphaOpaque = false;
	std::vector<std::byte> dds; // the whole file, with all mips
};

// content of an imported texture file, and the settings of textures in the asset list. Needs no Graphics
namespace TextureFile
{
	// of the layout, raise it when the content changes
	constexpr std::uint32_t version = 1;

	std::vector<std::byte> Write(const TextureContent& texture);

	// throws with the reason for data which is damaged
	TextureContent Read(std::span<const std::byte> content);

	// the imported texture of a source path, from the shared library. Throws if it wasn't imported with these settings
	TextureContent Load(std::string_view path, const AssetSettings& settings);

	// without settings it is a color image. usage=data, mips=no and compression=no change that, all else throws
	TextureSettings GetSettings(const AssetSettings& settings);
	AssetSettings MakeAssetSettings(const TextureSettings& settings);
}
