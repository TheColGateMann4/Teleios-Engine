#include "TextureSettings.h"

#include <DirectXTex.h>

namespace TextureFormat
{
	TextureSettings MakeSettings(TextureType type, int flags)
	{
		TextureSettings settings;
		settings.srgb = IsSRGBTypeTexture(type);
		settings.mips = !(flags & TextureFlags::NoMipMapping);
		settings.compression = !(flags & TextureFlags::NoCompression);
		settings.alphaMatters = type == TextureType::texture_albedo; // only albedo alpha is read by the shaders

		return settings;
	}

	bool IsSRGBTypeTexture(TextureType type)
	{
		switch (type)
		{
		case TextureType::texture_albedo:
			return true;

		default:
			return false;
		}
	}

	DXGI_FORMAT GetCorrectedFormat(DXGI_FORMAT format)
	{
		switch (format)
		{
			case DXGI_FORMAT_B8G8R8X8_UNORM:
				return DXGI_FORMAT_B8G8R8A8_UNORM;
			case DXGI_FORMAT_D24_UNORM_S8_UINT:
				return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;

			default:
				return format;
		}
	}

	DXGI_FORMAT GetLinearFormat(DXGI_FORMAT format)
	{
		switch (format)
		{
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
			return DXGI_FORMAT_R8G8B8A8_UNORM;

		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
		case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
			return DXGI_FORMAT_B8G8R8A8_UNORM;

		default:
			return format;
		}
	}

	DXGI_FORMAT GetSRGBFormat(DXGI_FORMAT format)
	{
		switch (format)
		{
			case DXGI_FORMAT_R8G8B8A8_UNORM:
				return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

			case DXGI_FORMAT_B8G8R8A8_UNORM:
				return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;

			case DXGI_FORMAT_BC1_UNORM:
				return DXGI_FORMAT_BC1_UNORM_SRGB;

			case DXGI_FORMAT_BC3_UNORM:
				return DXGI_FORMAT_BC3_UNORM_SRGB;

			default:
				return format;
		}
	}

	DXGI_FORMAT GetCompressedFormat(DXGI_FORMAT format, bool withAlpha)
	{
		DXGI_FORMAT compressed = DXGI_FORMAT_UNKNOWN;

		const size_t numChannels = DirectX::BitsPerPixel(format) / DirectX::BitsPerColor(format);

		if (numChannels == 1)
			compressed = DXGI_FORMAT_BC4_UNORM;
		else if (numChannels == 2)
			compressed = DXGI_FORMAT_BC5_UNORM;
		else
			compressed = withAlpha ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC1_UNORM; // BC1 has only one bit of alpha, but takes half the memory

		return DirectX::IsSRGB(format) ? GetSRGBFormat(compressed) : compressed;
	}
}
