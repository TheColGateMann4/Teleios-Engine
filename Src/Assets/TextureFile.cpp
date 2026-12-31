#include "TextureFile.h"
#include "Assets/AssetLibrary.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/ObjectReader.h"

#include <DirectXTex.h>

#include <algorithm>
#include <cstring>

namespace
{
	// the limits of D3D12
	constexpr size_t maxSize = 16384;
	constexpr size_t maxMipCount = 15;

	struct SavedTexture
	{
		std::uint32_t format = 0;
		std::uint32_t originalFormat = 0;
		bool isAlphaOpaque = false;
	};

	void Describe(TypeBuilder<SavedTexture>& type)
	{
		type.SetName("Texture");
		type.Field("format", &SavedTexture::format);
		type.Field("originalFormat", &SavedTexture::originalFormat);
		type.Field("isAlphaOpaque", &SavedTexture::isAlphaOpaque);
	}

	void Check(bool isRight, const char* reason)
	{
		if (!isRight)
		{
			THROW_INTERNAL_ERROR((std::string("Texture content: ") + reason).c_str());
		}
	}

	// the header is checked before DirectXTex allocates what it says
	void CheckDDS(std::span<const std::byte> dds, DXGI_FORMAT format)
	{
		DirectX::TexMetadata metadata = {};

		Check(SUCCEEDED(DirectX::GetMetadataFromDDSMemory(dds.data(), dds.size(), DirectX::DDS_FLAGS_NONE, metadata)), "the DDS header is damaged");
		Check(metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE2D && metadata.arraySize == 1 && metadata.depth == 1, "it is not a single 2D texture");
		Check(metadata.width >= 1 && metadata.width <= maxSize && metadata.height >= 1 && metadata.height <= maxSize, "wrong size");
		Check(metadata.mipLevels >= 1 && metadata.mipLevels <= maxMipCount, "wrong number of mips");
		Check(metadata.format == format, "the format of the DDS differs");

		size_t size = 0;

		for (size_t mip = 0; mip < metadata.mipLevels; mip++)
		{
			size_t rowPitch = 0;
			size_t slicePitch = 0;

			Check(SUCCEEDED(DirectX::ComputePitch(format, std::max<size_t>(metadata.width >> mip, 1), std::max<size_t>(metadata.height >> mip, 1), rowPitch, slicePitch)), "unknown format");

			size += slicePitch;
		}

		Check(size <= dds.size(), "the pixels are cut off");
	}
}

std::vector<std::byte> TextureFile::Write(const TextureContent& texture)
{
	CheckDDS(texture.dds, texture.format);

	Check(texture.dds.size() <= std::numeric_limits<std::uint32_t>::max(), "the texture is too large");

	const SavedTexture saved = { static_cast<std::uint32_t>(texture.format), static_cast<std::uint32_t>(texture.originalFormat), texture.isAlphaOpaque };

	ObjectWriter writer;
	writer.Write(saved);

	writer.GetValues().Write(static_cast<std::uint32_t>(texture.dds.size()));
	writer.GetValues().WriteBytes(texture.dds);

	return writer.Finish();
}

TextureContent TextureFile::Read(std::span<const std::byte> content)
{
	ObjectReader reader(content);
	SavedTexture saved;

	Check(reader.Read(saved) && reader.GetIssues().empty(), "the facts are damaged");

	PacketReader& values = reader.GetValues();

	const std::uint32_t size = values.ReadCount(1);
	const std::span<const std::byte> dds = values.ReadBytes(size);

	Check(values.IsValid() && values.IsAtEnd(), "the size of the content is wrong");

	TextureContent texture;
	texture.format = static_cast<DXGI_FORMAT>(saved.format);
	texture.originalFormat = static_cast<DXGI_FORMAT>(saved.originalFormat);
	texture.isAlphaOpaque = saved.isAlphaOpaque;

	Check(DirectX::BitsPerPixel(texture.originalFormat) != 0, "unknown original format");

	CheckDDS(dds, texture.format);

	texture.dds.assign(dds.begin(), dds.end());

	return texture;
}

TextureContent TextureFile::Load(std::string_view path, const AssetSettings& settings)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return Read(library.Load(library.Require(path, AssetType::Texture, settings), AssetType::Texture, version));
}

TextureSettings TextureFile::GetSettings(const AssetSettings& settings)
{
	TextureType type = TextureType::texture_albedo;
	int flags = TextureFlags::None;

	for (const auto& [name, value] : settings)
	{
		if (name == "usage" && value == "data")
			type = TextureType::texture_normal; // like all other types
		else if (name == "mips" && value == "no")
			flags |= TextureFlags::NoMipMapping;
		else if (name == "compression" && value == "no")
			flags |= TextureFlags::NoCompression;
		else
		{
			THROW_INTERNAL_ERROR(("Unknown setting of a texture: " + name + "=" + value).c_str());
		}
	}

	return TextureFormat::MakeSettings(type, flags);
}

AssetSettings TextureFile::MakeAssetSettings(const TextureSettings& settings)
{
	AssetSettings result;

	if (!settings.srgb)
		result.emplace("usage", "data");

	if (!settings.mips)
		result.emplace("mips", "no");

	if (!settings.compression)
		result.emplace("compression", "no");

	return result;
}
