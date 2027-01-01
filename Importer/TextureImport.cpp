#include "TypeImporter.h"
#include "TextureProcessor.h"
#include "Assets/TextureFile.h"
#include "Macros/ErrorMacros.h"

#include <DirectXTex.h>

namespace
{
	// also raise it when TextureProcessor makes other pixels or formats from the same image
	constexpr std::uint32_t importerVersion = 3;

	std::vector<std::string> FindDependencies(const std::filesystem::path&, const AssetListEntry& entry)
	{
		// a hand made dds beside the image is used instead of it
		std::string handMade = std::filesystem::path(entry.path).replace_extension(".dds").generic_string();

		// the source itself is watched anyway
		if (GetAssetPathKey(handMade) == GetAssetPathKey(entry.path))
			return {};

		return { std::move(handMade) };
	}

	ImportOutput Import(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		const std::string path = (root / entry.path).string();
		const TextureSettings settings = TextureFile::GetSettings(entry.settings);

		const ComScope com;

		const TextureInfo info = TextureProcessor::ReadInfo(path, settings);
		DirectX::ScratchImage image = TextureProcessor::Process(path, settings, info, false);

		// the format as it is uploaded, a hand made dds may have another one than the image
		const DXGI_FORMAT format = TextureProcessor::GetFormatForUpload(image.GetMetadata().format, settings);

		THROW_INTERNAL_ERROR_IF(("Could not set the format of " + path).c_str(), !image.OverrideFormat(format));

		DirectX::Blob dds;

		THROW_INTERNAL_ERROR_IF(("Could not write the DDS of " + path).c_str(), FAILED(DirectX::SaveToDDSMemory(
			image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::DDS_FLAGS_FORCE_DX10_EXT, dds)));

		const std::byte* begin = static_cast<const std::byte*>(static_cast<const void*>(dds.GetBufferPointer()));

		TextureContent texture;
		texture.format = format;
		texture.originalFormat = info.originalFormat;
		texture.isAlphaOpaque = info.isAlphaOpaque;
		texture.dds.assign(begin, begin + dds.GetBufferSize());

		return { TextureFile::Write(texture), {} };
	}
}

const TypeImporter textureImporter = { AssetType::Texture, importerVersion, TextureFile::version, FindDependencies, Import };
