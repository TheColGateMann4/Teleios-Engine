#include "Importer/TextureProcessor.h"
#include "Error/ErrorHandler.h"
#include "System/JobSystem.h"
#include "AudioTestTools.h"

#include <doctest/doctest.h>

#include <DirectXTex.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
	// a folder with small images made for the test, removed afterwards
	struct ImageFolder
	{
		std::filesystem::path path;

		ImageFolder()
		{
			path = std::filesystem::temp_directory_path() /
				("TeleiosTextureProcessor_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

			std::filesystem::create_directories(path);
		}

		~ImageFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		std::string File(const char* name) const
		{
			return (path / name).string();
		}
	};

	DirectX::ScratchImage MakeImage(size_t size, bool withAlpha)
	{
		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, size, size, 1, 1)));

		const DirectX::Image& picture = *image.GetImage(0, 0, 0);

		for (size_t y = 0; y < size; y++)
			for (size_t x = 0; x < size; x++)
			{
				uint8_t* pixel = picture.pixels + y * picture.rowPitch + x * 4;

				pixel[0] = static_cast<uint8_t>(x * 3);
				pixel[1] = static_cast<uint8_t>(y * 5);
				pixel[2] = static_cast<uint8_t>((x ^ y) * 7);
				pixel[3] = static_cast<uint8_t>(withAlpha ? x * 4 : 255);
			}

		return image;
	}

	void WritePNG(const std::string& path, bool withAlpha)
	{
		const ComScope com;
		const DirectX::ScratchImage image = MakeImage(64, withAlpha);

		REQUIRE(SUCCEEDED(DirectX::SaveToWICFile(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE,
			DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), std::filesystem::path(path).c_str())));
	}

	void WriteTGA(const std::string& path)
	{
		const DirectX::ScratchImage image = MakeImage(32, true);

		REQUIRE(SUCCEEDED(DirectX::SaveToTGAFile(*image.GetImage(0, 0, 0), std::filesystem::path(path).c_str())));
	}

	void WriteHDR(const std::string& path)
	{
		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 32, 16, 1, 1)));

		float* values = reinterpret_cast<float*>(image.GetPixels());

		for (size_t i = 0; i < image.GetPixelsSize() / sizeof(float); i++)
			values[i] = static_cast<float>(i % 13);

		REQUIRE(SUCCEEDED(DirectX::SaveToHDRFile(*image.GetImage(0, 0, 0), std::filesystem::path(path).c_str())));
	}

	// each mip has a color of its own, so that made ones can be told from those of the file
	DirectX::ScratchImage MakeMips(DXGI_FORMAT format, size_t width, size_t height, size_t mipLevels)
	{
		DirectX::ScratchImage image;
		REQUIRE(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, mipLevels)));

		for (size_t mip = 0; mip < mipLevels; mip++)
		{
			const DirectX::Image& picture = *image.GetImage(mip, 0, 0);

			for (size_t i = 0; i < picture.slicePitch; i++)
				picture.pixels[i] = static_cast<uint8_t>(i % 4 == 3 ? 255 : 40 * (mip + 1) % 256);
		}

		if (format == DXGI_FORMAT_R8G8B8A8_UNORM)
			return image;

		DirectX::ScratchImage converted;

		if (DirectX::IsCompressed(format))
			REQUIRE(SUCCEEDED(DirectX::Compress(image.GetImages(), image.GetImageCount(), image.GetMetadata(), format,
				DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted)));
		else
			REQUIRE(SUCCEEDED(DirectX::Convert(image.GetImages(), image.GetImageCount(), image.GetMetadata(), format,
				DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted)));

		return converted;
	}

	void WriteDDS(const std::string& path, const DirectX::ScratchImage& image)
	{
		REQUIRE(SUCCEEDED(DirectX::SaveToDDSFile(image.GetImages(), image.GetImageCount(), image.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, std::filesystem::path(path).c_str())));
	}

	bool HasSamePixels(const DirectX::ScratchImage& first, const DirectX::ScratchImage& second)
	{
		return first.GetPixelsSize() == second.GetPixelsSize() &&
			std::memcmp(first.GetPixels(), second.GetPixels(), first.GetPixelsSize()) == 0;
	}

	bool AreIdentical(const DirectX::ScratchImage& first, const DirectX::ScratchImage& second)
	{
		const DirectX::TexMetadata& a = first.GetMetadata();
		const DirectX::TexMetadata& b = second.GetMetadata();

		return a.width == b.width && a.height == b.height && a.mipLevels == b.mipLevels && a.format == b.format &&
			first.GetPixelsSize() == second.GetPixelsSize() &&
			std::memcmp(first.GetPixels(), second.GetPixels(), first.GetPixelsSize()) == 0;
	}

	// checks that the processed image is what the info promised
	DirectX::ScratchImage ProcessAndCheck(const std::string& path, const TextureSettings& settings, const TextureInfo& info)
	{
		DirectX::ScratchImage image = TextureProcessor::Process(path, settings, info);

		const DirectX::TexMetadata& metadata = image.GetMetadata();

		CHECK(metadata.width == info.width);
		CHECK(metadata.height == info.height);
		CHECK(metadata.mipLevels == info.mipLevels);
		// as for the upload, the settings decide about sRGB, not the image
		CHECK(TextureProcessor::GetFormatForUpload(metadata.format, settings) == info.format);

		return image;
	}

	std::string GetErrorOfReading(const std::string& path)
	{
		try
		{
			TextureProcessor::ReadInfo(path, TextureFormat::MakeSettings(TextureType::texture_albedo));
		}
		catch (const ErrorHandler::Exception& exception)
		{
			return exception.what();
		}

		return {};
	}
}

TEST_SUITE("TextureProcessor")
{
	TEST_CASE("color images get mips and BC1, sRGB only for albedo")
	{
		const std::string path = AudioTestTools::GetAssetPath("Images/brickwall.jpg");

		const TextureSettings albedo = TextureFormat::MakeSettings(TextureType::texture_albedo);
		const TextureInfo info = TextureProcessor::ReadInfo(path, albedo);

		CHECK(info.width == 1024);
		CHECK(info.height == 1024);
		CHECK(info.mipLevels == 11);
		CHECK(info.format == DXGI_FORMAT_BC1_UNORM_SRGB);
		CHECK_FALSE(info.compressWithAlpha);
		CHECK_FALSE(info.handMadeImagePath.has_value());

		ProcessAndCheck(path, albedo, info);

		const TextureSettings normal = TextureFormat::MakeSettings(TextureType::texture_normal);
		const TextureInfo normalInfo = TextureProcessor::ReadInfo(path, normal);

		CHECK(normalInfo.format == DXGI_FORMAT_BC1_UNORM);
	}

	TEST_CASE("albedo with alpha gets BC3")
	{
		const ImageFolder folder;
		WritePNG(folder.File("alpha.png"), true);
		WriteTGA(folder.File("alpha.tga"));

		const TextureSettings settings = TextureFormat::MakeSettings(TextureType::texture_albedo);

		for (const char* name : { "alpha.png", "alpha.tga" })
		{
			const TextureInfo info = TextureProcessor::ReadInfo(folder.File(name), settings);

			CHECK(info.compressWithAlpha);
			CHECK(info.format == DXGI_FORMAT_BC3_UNORM_SRGB);

			ProcessAndCheck(folder.File(name), settings, info);
		}
	}

	TEST_CASE("mips and compression can be left out")
	{
		const ImageFolder folder;
		WritePNG(folder.File("plain.png"), false);
		WriteHDR(folder.File("sky.hdr"));

		const TextureSettings settings = TextureFormat::MakeSettings(TextureType::texture_none, TextureFlags::NoMipMapping | TextureFlags::NoCompression);

		const TextureInfo info = TextureProcessor::ReadInfo(folder.File("plain.png"), settings);

		CHECK(info.mipLevels == 1);
		CHECK_FALSE(DirectX::IsCompressed(info.format));
		ProcessAndCheck(folder.File("plain.png"), settings, info);

		const TextureInfo hdrInfo = TextureProcessor::ReadInfo(folder.File("sky.hdr"), settings);

		CHECK(hdrInfo.width == 32);
		CHECK(hdrInfo.height == 16);
		CHECK(hdrInfo.mipLevels == 1);
		CHECK(hdrInfo.format == DXGI_FORMAT_R9G9B9E5_SHAREDEXP);
		ProcessAndCheck(folder.File("sky.hdr"), settings, hdrInfo);
	}

	TEST_CASE("hdr images keep their colors, also above 1")
	{
		const ImageFolder folder;
		WriteHDR(folder.File("sky.hdr"));

		// compression and mips don't make another format of it
		const TextureSettings settings = TextureFormat::MakeSettings(TextureType::texture_none);
		const TextureInfo info = TextureProcessor::ReadInfo(folder.File("sky.hdr"), settings);

		CHECK(info.format == DXGI_FORMAT_R9G9B9E5_SHAREDEXP);

		const DirectX::ScratchImage packed = ProcessAndCheck(folder.File("sky.hdr"), settings, info);

		DirectX::ScratchImage source;
		DirectX::ScratchImage unpacked;

		REQUIRE(SUCCEEDED(DirectX::LoadFromHDRFile(std::filesystem::path(folder.File("sky.hdr")).c_str(), nullptr, source)));
		REQUIRE(SUCCEEDED(DirectX::Convert(*packed.GetImage(0, 0, 0), DXGI_FORMAT_R32G32B32A32_FLOAT, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, unpacked)));

		const float* expected = reinterpret_cast<const float*>(source.GetPixels());
		const float* actual = reinterpret_cast<const float*>(unpacked.GetPixels());

		float largest = 0.0f;
		float largestError = 0.0f;

		for (size_t i = 0; i < 32 * 16 * 4; i++)
		{
			if (i % 4 == 3)
				continue;

			largest = std::max(largest, expected[i]);
			largestError = std::max(largestError, std::abs(expected[i] - actual[i]));
		}

		CHECK(largest > 1.0f);
		CHECK(largestError <= largest / 256.0f);
	}

	TEST_CASE("a compressed hand made dds is used as it is")
	{
		const ImageFolder folder;
		WritePNG(folder.File("image.png"), false);

		struct Case
		{
			DXGI_FORMAT format;
			DXGI_FORMAT colorFormat;
			size_t width;
			size_t height;
			size_t mipLevels;
		};

		// square, tall, wide, and one which doesn't have all mips
		const Case cases[] = { { DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_BC7_UNORM_SRGB, 16, 16, 5 }, { DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, 16, 64, 7 },
			{ DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, 64, 16, 7 }, { DXGI_FORMAT_BC5_UNORM, DXGI_FORMAT_BC5_UNORM, 32, 32, 3 } };

		const TextureSettings albedo = TextureFormat::MakeSettings(TextureType::texture_albedo);
		const TextureSettings normal = TextureFormat::MakeSettings(TextureType::texture_normal);

		for (const Case& made : cases)
		{
			CAPTURE(made.format);

			const DirectX::ScratchImage dds = MakeMips(made.format, made.width, made.height, made.mipLevels);
			WriteDDS(folder.File("image.dds"), dds);

			const TextureInfo info = TextureProcessor::ReadInfo(folder.File("image.png"), albedo);

			CHECK(info.handMadeImagePath.has_value());
			CHECK(info.width == made.width);
			CHECK(info.height == made.height);
			CHECK(info.mipLevels == made.mipLevels);
			CHECK(info.format == made.colorFormat);
			CHECK(HasSamePixels(ProcessAndCheck(folder.File("image.png"), albedo, info), dds));

			CHECK(TextureProcessor::ReadInfo(folder.File("image.png"), normal).format == made.format);
		}
	}

	TEST_CASE("an uncompressed hand made dds gets only what it doesn't have")
	{
		const ImageFolder folder;
		const std::string path = folder.File("alone.dds"); // without an image beside it

		const TextureSettings settings = TextureFormat::MakeSettings(TextureType::texture_albedo);
		const TextureSettings plain = TextureFormat::MakeSettings(TextureType::texture_none, TextureFlags::NoCompression);

		const DirectX::ScratchImage withMips = MakeMips(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 32, 6);
		WriteDDS(path, withMips);

		CHECK(HasSamePixels(ProcessAndCheck(path, plain, TextureProcessor::ReadInfo(path, plain)), withMips));

		// its alpha is kept, as for other images
		const TextureInfo info = TextureProcessor::ReadInfo(path, settings);
		CHECK(info.format == DXGI_FORMAT_BC3_UNORM_SRGB);

		const DirectX::ScratchImage compressed = ProcessAndCheck(path, settings, info);

		// the second mip has its own color, and not the one of the first
		DirectX::ScratchImage unpacked;
		REQUIRE(SUCCEEDED(DirectX::Decompress(*compressed.GetImage(1, 0, 0), DXGI_FORMAT_R8G8B8A8_UNORM, unpacked)));
		CHECK(std::abs(unpacked.GetPixels()[0] - 80) <= 4);

		WriteDDS(path, MakeMips(DXGI_FORMAT_B8G8R8X8_UNORM, 32, 32, 1));

		const TextureInfo opaque = TextureProcessor::ReadInfo(path, settings);
		CHECK(opaque.isAlphaOpaque);
		CHECK(opaque.mipLevels == 6);
		CHECK(opaque.format == DXGI_FORMAT_BC1_UNORM_SRGB);
		ProcessAndCheck(path, settings, opaque);

		WriteDDS(path, MakeMips(DXGI_FORMAT_R16G16B16A16_FLOAT, 32, 32, 1));

		const TextureInfo hdr = TextureProcessor::ReadInfo(path, plain);
		CHECK(hdr.format == DXGI_FORMAT_R9G9B9E5_SHAREDEXP);
		ProcessAndCheck(path, plain, hdr);
	}

	TEST_CASE("a hand made dds which can't be used says why")
	{
		const ImageFolder folder;
		const std::string path = folder.File("made.dds");

		WriteDDS(path, MakeMips(DXGI_FORMAT_BC1_UNORM, 32, 32, 1));

		const std::string error = GetErrorOfReading(path);
		CHECK(error.find("made.dds") != std::string::npos);
		CHECK(error.find("mips=no") != std::string::npos);

		const TextureSettings noMips = TextureFormat::MakeSettings(TextureType::texture_albedo, TextureFlags::NoMipMapping);
		ProcessAndCheck(path, noMips, TextureProcessor::ReadInfo(path, noMips));

		DirectX::ScratchImage cube;
		REQUIRE(SUCCEEDED(cube.InitializeCube(DXGI_FORMAT_R8G8B8A8_UNORM, 8, 8, 1, 1)));
		WriteDDS(path, cube);
		CHECK(GetErrorOfReading(path).find("single 2D texture") != std::string::npos);

		std::ofstream(path) << "text";
		CHECK(GetErrorOfReading(path).find("made.dds") != std::string::npos);
	}

	TEST_CASE("errors name the file")
	{
		const ImageFolder folder;

		CHECK(GetErrorOfReading(folder.File("missing.png")).find("missing.png") != std::string::npos);

		std::ofstream(folder.File("unknown.xyz")) << "text";
		CHECK(GetErrorOfReading(folder.File("unknown.xyz")).find("unknown.xyz") != std::string::npos);

		std::ofstream(folder.File("broken.png")) << "text";
		CHECK(GetErrorOfReading(folder.File("broken.png")).find("broken.png") != std::string::npos);
	}

	TEST_CASE("jobs make the same bytes as the main thread")
	{
		const ImageFolder folder;
		WritePNG(folder.File("alpha.png"), true);
		WritePNG(folder.File("plain.png"), false);
		WriteTGA(folder.File("alpha.tga"));

		const std::vector<std::string> paths = { folder.File("alpha.png"), folder.File("plain.png"), folder.File("alpha.tga") };
		const TextureSettings settings = TextureFormat::MakeSettings(TextureType::texture_albedo);

		// the first use of WIC may be on a thread which ends before the others
		std::thread([&] { TextureProcessor::ReadInfo(paths[0], settings); }).join();

		std::vector<DirectX::ScratchImage> expected;

		for (const std::string& path : paths)
			expected.push_back(TextureProcessor::Process(path, settings, TextureProcessor::ReadInfo(path, settings)));

		JobSystem jobs(4);
		std::vector<Job<DirectX::ScratchImage>> results;

		for (size_t i = 0; i < 24; i++)
			results.push_back(jobs.Run([path = paths[i % paths.size()], settings]
				{
					return TextureProcessor::Process(path, settings, TextureProcessor::ReadInfo(path, settings), false);
				}));

		for (size_t i = 0; i < results.size(); i++)
			CHECK(AreIdentical(results[i].Get(), expected[i % paths.size()]));
	}
}
