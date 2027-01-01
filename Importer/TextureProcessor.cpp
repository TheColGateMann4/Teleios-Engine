#include "TextureProcessor.h"
#include "Macros/ErrorMacros.h"

#include <DirectXTex.h>
#include <wincodec.h>
#include <combaseapi.h>
#include <wrl.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace
{
	enum class ProcessingStage
	{
		unprocessed,
		mipmaps,
		compressed // if there are no mip maps in compressed texture we are going to throw
	};

	// like THROW_ERROR_NO_MSGS, but the exception names the file
	#define THROW_FILE_ERROR(statement, path) if((hr = statement) != S_OK) { ThrowFileError(__LINE__, __FUNCTION__, hr, path); }

	[[noreturn]] void ThrowFileError(unsigned int line, const char* function, HRESULT hr, const std::string& path)
	{
		const std::string message = "Failed to process texture " + path + ": " + ErrorHandler::StandardException(line, __FILE__, function, hr).GetErrorString();

		throw ErrorHandler::InternalException{ line, __FILE__, function, message.c_str() };
	}

	std::wstring Widen(const std::string& path)
	{
		return std::wstring(path.begin(), path.end());
	}

	DirectX::WIC_FLAGS GetWICFlags(const TextureSettings& settings)
	{
		return settings.srgb ? DirectX::WIC_FLAGS_FORCE_SRGB : DirectX::WIC_FLAGS_IGNORE_SRGB;
	}

	std::optional<std::wstring> GetDDSImagePath(const std::string& path)
	{
		std::filesystem::path imagePath = path;

		THROW_INTERNAL_ERROR_IF(("File does not exist: " + path).c_str(), !std::filesystem::exists(imagePath));
		THROW_INTERNAL_ERROR_IF(("Path was not pointing to a file: " + path).c_str(), !std::filesystem::is_regular_file(imagePath));

		imagePath.replace_extension(".dds");

		// checking in target image path
		if (std::filesystem::exists(imagePath))
			return imagePath;

		return std::nullopt;
	}

	// the metadata of DirectXTex can't tell, since it has already converted pixel formats without alpha to formats with it
	bool HasWICAlphaChannel(const std::string& path)
	{
		HRESULT hr;

		bool isWIC2 = false;
		IWICImagingFactory* pFactory = DirectX::GetWICFactory(isWIC2);

		THROW_INTERNAL_ERROR_IF(("Failed to get WIC factory for " + path).c_str(), pFactory == nullptr);

		const std::wstring wPath = Widen(path);

		Microsoft::WRL::ComPtr<IWICBitmapDecoder> pDecoder;
		THROW_FILE_ERROR(pFactory->CreateDecoderFromFilename(wPath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &pDecoder), path);

		Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> pFrame;
		THROW_FILE_ERROR(pDecoder->GetFrame(0, &pFrame), path);

		WICPixelFormatGUID pixelFormat = {};
		THROW_FILE_ERROR(pFrame->GetPixelFormat(&pixelFormat), path);

		Microsoft::WRL::ComPtr<IWICComponentInfo> pComponentInfo;
		THROW_FILE_ERROR(pFactory->CreateComponentInfo(pixelFormat, &pComponentInfo), path);

		Microsoft::WRL::ComPtr<IWICPixelFormatInfo2> pFormatInfo;
		THROW_FILE_ERROR(pComponentInfo.As(&pFormatInfo), path);

		BOOL supportsTransparency = FALSE;
		THROW_FILE_ERROR(pFormatInfo->SupportsTransparency(&supportsTransparency), path);

		// indexed formats have their alpha in the palette
		WICPixelFormatNumericRepresentation representation = WICPixelFormatNumericRepresentationUnspecified;
		THROW_FILE_ERROR(pFormatInfo->GetNumericRepresentation(&representation), path);

		if (representation == WICPixelFormatNumericRepresentationIndexed)
		{
			Microsoft::WRL::ComPtr<IWICPalette> pPalette;
			THROW_FILE_ERROR(pFactory->CreatePalette(&pPalette), path);
			THROW_FILE_ERROR(pFrame->CopyPalette(pPalette.Get()), path);

			BOOL hasAlpha = FALSE;
			THROW_FILE_ERROR(pPalette->HasAlpha(&hasAlpha), path);

			return hasAlpha;
		}

		return supportsTransparency;
	}

	// like the .hdr file three colors with one exponent, but with a bit more for each color, so nothing is lost.
	// BC6H would take a quarter of it, but DirectXTex needs minutes for one sky, and hours in Debug
	constexpr DXGI_FORMAT hdrFormat = DXGI_FORMAT_R9G9B9E5_SHAREDEXP;

	ProcessingStage LoadDDSImage(const std::string& path, const TextureInfo& info, DirectX::ScratchImage& targetImage)
	{
		HRESULT hr;

		THROW_FILE_ERROR(DirectX::LoadFromDDSFile(
			info.handMadeImagePath->c_str(),
			DirectX::DDS_FLAGS_NONE,
			nullptr,
			targetImage
		), path);

		const DirectX::TexMetadata& readImageMetaData = targetImage.GetMetadata();
		unsigned int readImageMipsLevels = static_cast<unsigned int>(readImageMetaData.mipLevels);

		bool isCompressed = DirectX::IsCompressed(readImageMetaData.format);
		bool hasMips = readImageMipsLevels > 1;

		THROW_INTERNAL_ERROR_IF(("Read image had wrong number of mip levels: " + path).c_str(), info.mipLevels != readImageMipsLevels);
		THROW_INTERNAL_ERROR_IF(("Read image didn't have mips, but was already compressed: " + path).c_str(), isCompressed && !hasMips);

		if (isCompressed)
			return ProcessingStage::compressed;

		if (hasMips)
			return ProcessingStage::mipmaps;

		return ProcessingStage::unprocessed;
	}

	ProcessingStage LoadSourceImage(const std::string& path, const TextureSettings& settings, const TextureInfo& info, DirectX::ScratchImage& targetImage)
	{
		if (info.handMadeImagePath)
			return LoadDDSImage(path, info, targetImage);

		HRESULT hr;

		const std::wstring wPath = Widen(path);

		switch (TextureProcessor::GetSourceType(path))
		{
			case TextureSourceType::WIC:
			{
				THROW_FILE_ERROR(DirectX::LoadFromWICFile(wPath.c_str(), GetWICFlags(settings), nullptr, targetImage), path);
				break;
			}
			case TextureSourceType::TGA:
			{
				THROW_FILE_ERROR(DirectX::LoadFromTGAFile(wPath.c_str(), nullptr, targetImage), path);
				break;
			}
			case TextureSourceType::HDR:
			{
				THROW_FILE_ERROR(DirectX::LoadFromHDRFile(wPath.c_str(), nullptr, targetImage), path);
				break;
			}
			case TextureSourceType::DDS:
			default:
				THROW_INTERNAL_ERROR(("Unhandled texture file type: " + path).c_str());
		}

		return ProcessingStage::unprocessed;
	}
}

ComScope::ComScope()
{
	// DirectXTex keeps its WIC factory in a static. This keeps the multithreaded apartment alive
	// for the whole process, so the factory stays valid when the thread which created it ends
	static const HRESULT usageResult = [] { CO_MTA_USAGE_COOKIE cookie = {}; return CoIncrementMTAUsage(&cookie); }();

	HRESULT hr;
	THROW_ERROR_NO_MSGS(usageResult);

	const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	// the thread already has another kind of apartment, which works as well
	if (result == RPC_E_CHANGED_MODE)
		return;

	// S_FALSE, already initialized, has to be balanced too
	THROW_ERROR_NO_MSGS(result == S_FALSE ? S_OK : result);

	m_initialized = true;
}

ComScope::~ComScope()
{
	if (m_initialized)
		CoUninitialize();
}

namespace TextureProcessor
{
	TextureSourceType GetSourceType(const std::string& path)
	{
		std::string extension = std::filesystem::path(path).extension().string();

		std::transform(
			extension.begin(),
			extension.end(),
			extension.begin(),
			[](unsigned char c)
			{
				return std::tolower(c);
			}
		);

		if (extension == ".png" ||
			extension == ".jpg" ||
			extension == ".jpeg" ||
			extension == ".bmp" ||
			extension == ".gif" ||
			extension == ".tif" ||
			extension == ".tiff")
			return TextureSourceType::WIC;

		if (extension == ".tga")
			return TextureSourceType::TGA;

		if (extension == ".hdr")
			return TextureSourceType::HDR;

		if (extension == ".dds")
			return TextureSourceType::DDS;

		THROW_INTERNAL_ERROR(("Failed to map extension to texture data type: " + path).c_str());
	}

	TextureInfo ReadInfo(const std::string& path, const TextureSettings& settings)
	{
		const ComScope com;

		const TextureSourceType sourceType = GetSourceType(path);

		TextureInfo info;
		info.handMadeImagePath = GetDDSImagePath(path);

		const std::wstring wPath = Widen(path);
		DirectX::TexMetadata metaData = {};

		HRESULT hr;

		if (sourceType == TextureSourceType::WIC)
		{
			THROW_FILE_ERROR(DirectX::GetMetadataFromWICFile(wPath.c_str(), GetWICFlags(settings), metaData), path);
		}
		else if (sourceType == TextureSourceType::TGA)
		{
			THROW_FILE_ERROR(DirectX::GetMetadataFromTGAFile(wPath.c_str(), metaData), path);
		}
		else if (sourceType == TextureSourceType::HDR)
		{
			THROW_FILE_ERROR(DirectX::GetMetadataFromHDRFile(wPath.c_str(), metaData), path);
		}
		else
		{
			THROW_INTERNAL_ERROR(("Used unhandled texture file type: " + path).c_str());
		}

		DXGI_FORMAT format = TextureFormat::GetCorrectedFormat(metaData.format);
		format = settings.srgb ? TextureFormat::GetSRGBFormat(format) : TextureFormat::GetLinearFormat(format);

		info.originalFormat = format;

		// hand made dds files were made for the format without alpha
		if (settings.compression && settings.alphaMatters && !info.handMadeImagePath)
		{
			if (sourceType == TextureSourceType::WIC)
				info.compressWithAlpha = HasWICAlphaChannel(path);
			else if (sourceType == TextureSourceType::TGA)
				info.compressWithAlpha = metaData.GetAlphaMode() != DirectX::TEX_ALPHA_MODE_OPAQUE;
		}

		info.format = settings.compression ? TextureFormat::GetCompressedFormat(format, info.compressWithAlpha) : format;

		if (sourceType == TextureSourceType::HDR && !info.handMadeImagePath)
			info.format = hdrFormat;

		info.width = metaData.width;
		info.height = metaData.height;
		info.isAlphaOpaque = metaData.GetAlphaMode() == DirectX::TEX_ALPHA_MODE_OPAQUE;
		info.mipLevels = settings.mips ? GetMipLevels(metaData.width) : 1;

		return info;
	}

	DirectX::ScratchImage Process(const std::string& path, const TextureSettings& settings, const TextureInfo& info, bool parallelCompression)
	{
		const ComScope com;

		HRESULT hr;

		DirectX::ScratchImage image;

		// reading image from file
		const ProcessingStage stage = LoadSourceImage(path, settings, info, image);

		if (stage == ProcessingStage::compressed)
			return image;

		// TODO: hand made dds files which have mips, but aren't compressed
		THROW_INTERNAL_ERROR_IF(("Hand made dds with mips has to be compressed: " + path).c_str(), stage == ProcessingStage::mipmaps);

		// generating mip mapps
		if (settings.mips)
		{
			DirectX::ScratchImage mipmappedImage;

			THROW_FILE_ERROR(DirectX::GenerateMipMaps(
				image.GetImages()[0],
				DirectX::TEX_FILTER_DEFAULT,
				info.mipLevels,
				mipmappedImage
			), path);

			image = std::move(mipmappedImage);
		}

		// whatever the settings say, since the other compressed formats end at 1
		if (!info.handMadeImagePath && GetSourceType(path) == TextureSourceType::HDR)
		{
			DirectX::ScratchImage packedImage;

			THROW_FILE_ERROR(DirectX::Convert(
				image.GetImages(),
				image.GetImageCount(),
				image.GetMetadata(),
				hdrFormat,
				DirectX::TEX_FILTER_DEFAULT,
				DirectX::TEX_THRESHOLD_DEFAULT,
				packedImage
			), path);

			return packedImage;
		}

		// compressing image to BC format
		if (settings.compression)
		{
			DirectX::ScratchImage compressedImage;

			const DirectX::TexMetadata& metadata = image.GetMetadata();

			THROW_FILE_ERROR(DirectX::Compress(
				image.GetImages(),
				image.GetImageCount(),
				metadata,
				TextureFormat::GetCompressedFormat(metadata.format, info.compressWithAlpha),
				parallelCompression ? DirectX::TEX_COMPRESS_PARALLEL : DirectX::TEX_COMPRESS_DEFAULT,
				DirectX::TEX_THRESHOLD_DEFAULT,
				compressedImage
			), path);

			image = std::move(compressedImage);
		}

		return image;
	}

	unsigned int GetMipLevels(size_t textureWidth)
	{
		THROW_INTERNAL_ERROR_IF("Texture width passed was equal to 0", textureWidth == 0);

		return static_cast<unsigned int>(std::floor(std::log2(textureWidth))) + 1;
	}
}
