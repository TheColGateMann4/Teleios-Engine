#pragma once
#include <dxgiformat.h>

// types, settings and formats of textures, shared by the engine and the importer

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

struct TextureSettings
{
	bool srgb = false;
	bool mips = true;
	bool compression = true;
	bool alphaMatters = false;
};

namespace TextureFormat
{
	TextureSettings MakeSettings(TextureType type, int flags = TextureFlags::None);

	bool IsSRGBTypeTexture(TextureType type);

	DXGI_FORMAT GetCorrectedFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetLinearFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetSRGBFormat(DXGI_FORMAT format);
	DXGI_FORMAT GetCompressedFormat(DXGI_FORMAT format, bool withAlpha = false);
}
