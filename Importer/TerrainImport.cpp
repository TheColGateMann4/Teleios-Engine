#include "TerrainImport.h"
#include "TextureProcessor.h"

#include "Assets/AssetTypes.h"
#include "Macros/ErrorMacros.h"
#include "Terrain/TerrainFile.h"

#include <DirectXTex.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>

namespace
{
	constexpr std::uint32_t maxTiles = 1024; // per side
	constexpr std::uint64_t maxPixels = 1ull << 28;

	struct Picture
	{
		size_t width = 0;
		size_t height = 0;
		std::vector<std::uint16_t> values; // row after row from the top
	};

	void Check(bool isRight, const std::filesystem::path& path, const char* reason)
	{
		THROW_INTERNAL_ERROR_IF(std::format("Can't make terrain of {}: {}", path.string(), reason).c_str(), !isRight);
	}

	Picture LoadRaw(const std::filesystem::path& path, const TerrainImport::Options& options)
	{
		std::ifstream file(path, std::ios::binary);
		Check(!!file, path, "the file is missing or can't be opened");

		const std::streamoff fileSize = file.seekg(0, std::ios::end).tellg();
		Check(fileSize > 0 && fileSize % 2 == 0 && static_cast<std::uint64_t>(fileSize) / 2 <= maxPixels, path, "the size of the file is not one of 16 bit values");

		const size_t count = static_cast<size_t>(fileSize) / 2;

		Picture picture;
		picture.width = options.rawWidth;
		picture.height = options.rawHeight;

		if (picture.width == 0 && picture.height == 0)
			picture.width = picture.height = static_cast<size_t>(std::llround(std::sqrt(static_cast<double>(count))));
		else if (picture.width == 0)
			picture.width = count / picture.height;
		else if (picture.height == 0)
			picture.height = count / picture.width;

		Check(picture.width * picture.height == count, path, "its values don't fill width and height, give them with width=... height=...");

		// as this program, the file is little endian
		picture.values.resize(count);
		file.seekg(0);
		file.read(reinterpret_cast<char*>(picture.values.data()), fileSize);

		Check(!!file, path, "the file could not be read");

		return picture;
	}

	Picture LoadImageFile(const std::filesystem::path& path)
	{
		const ComScope com;

		DirectX::TexMetadata metadata;
		DirectX::ScratchImage image;

		// no conversion of colors, the values are heights
		const HRESULT result = DirectX::LoadFromWICFile(path.c_str(), DirectX::WIC_FLAGS_IGNORE_SRGB, &metadata, image);

		Check(SUCCEEDED(result), path, "the picture can't be read");
		Check(metadata.format == DXGI_FORMAT_R16_UNORM, path, "it is not a greyscale picture with 16 bits");
		Check(std::uint64_t{ metadata.width } * metadata.height <= maxPixels, path, "the picture is too large");

		const DirectX::Image& pixels = *image.GetImage(0, 0, 0);

		Picture picture;
		picture.width = pixels.width;
		picture.height = pixels.height;
		picture.values.resize(picture.width * picture.height);

		for (size_t y = 0; y < picture.height; y++)
			std::memcpy(&picture.values[y * picture.width], pixels.pixels + y * pixels.rowPitch, picture.width * sizeof(std::uint16_t));

		return picture;
	}

	Picture Load(const std::filesystem::path& path, const TerrainImport::Options& options)
	{
		const std::string extension = GetAssetPathKey(path.extension().string());

		if (extension == ".raw" || extension == ".r16")
			return LoadRaw(path, options);

		Check(extension == ".png" || extension == ".tif" || extension == ".tiff", path, "only .png, .tif, .raw and .r16 files can be used");
		Check(options.rawWidth == 0 && options.rawHeight == 0, path, "width and height are only for RAW files");

		return LoadImageFile(path);
	}

	// where a sample of the whole grid lies between two pixels, the first and last ones of both fit together
	struct Position
	{
		size_t low = 0;
		size_t high = 0;
		double fraction = 0.0;
	};

	Position GetPosition(std::uint64_t sample, std::uint64_t sampleCount, size_t pixelCount)
	{
		// exact when both counts are equal
		const double position = static_cast<double>(sample * (pixelCount - 1)) / static_cast<double>(sampleCount - 1);

		Position result;
		result.low = std::min(static_cast<size_t>(position), pixelCount - 1);
		result.high = std::min(result.low + 1, pixelCount - 1);
		result.fraction = position - static_cast<double>(result.low);

		return result;
	}

	template<class T>
	T Parse(const std::string& name, const std::string& text)
	{
		T value = {};
		const char* end = text.data() + text.size();
		const std::from_chars_result result = std::from_chars(text.data(), end, value);

		THROW_INTERNAL_ERROR_IF(std::format("Setting {}={} of terrain is not a number", name, text).c_str(), result.ec != std::errc() || result.ptr != end);

		return value;
	}
}

TerrainImport::Options TerrainImport::GetOptions(const AssetSettings& settings)
{
	Options options;

	for (const auto& [name, value] : settings)
	{
		if (name == "size")
			options.size = Parse<float>(name, value);
		else if (name == "samples")
			options.heightSamples = Parse<std::uint32_t>(name, value);
		else if (name == "lowest")
			options.lowestHeight = Parse<float>(name, value);
		else if (name == "range")
			options.heightRange = Parse<float>(name, value);
		else if (name == "tilesx")
			options.tilesX = Parse<std::uint32_t>(name, value);
		else if (name == "tilesz")
			options.tilesZ = Parse<std::uint32_t>(name, value);
		else if (name == "weights")
			options.weightResolution = Parse<std::uint32_t>(name, value);
		else if (name == "width")
			options.rawWidth = Parse<std::uint32_t>(name, value);
		else if (name == "height")
			options.rawHeight = Parse<std::uint32_t>(name, value);
		else
			THROW_INTERNAL_ERROR(("Unknown setting of terrain: " + name).c_str());
	}

	return options;
}

std::vector<TerrainTileData> TerrainImport::MakeTiles(const std::filesystem::path& path, const Options& options)
{
	Check(options.tilesX >= 1 && options.tilesX <= maxTiles && options.tilesZ >= 1 && options.tilesZ <= maxTiles, path, "the number of tiles is out of range");

	// checks the values of the tiles before the picture is read
	const TerrainTileData empty = TerrainTileData::Create(options.size, options.heightSamples, options.lowestHeight, options.heightRange,
		{ TerrainLayer{ "Ground" } }, options.weightResolution);

	const Picture picture = Load(path, options);

	Check(picture.width >= 2 && picture.height >= 2, path, "the picture needs at least 2 pixels per side");

	const std::uint64_t cells = options.heightSamples - 1;
	const std::uint64_t totalX = options.tilesX * cells + 1;
	const std::uint64_t totalZ = options.tilesZ * cells + 1;

	std::vector<TerrainTileData> tiles(size_t{ options.tilesX } * options.tilesZ, empty);

	for (std::uint32_t tileZ = 0; tileZ < options.tilesZ; tileZ++)
		for (std::uint32_t tileX = 0; tileX < options.tilesX; tileX++)
		{
			TerrainTileData& tile = tiles[size_t{ tileZ } * options.tilesX + tileX];

			for (std::uint32_t z = 0; z < options.heightSamples; z++)
			{
				// the top row of the picture is at the highest z
				const Position row = GetPosition(totalZ - 1 - (tileZ * cells + z), totalZ, picture.height);

				for (std::uint32_t x = 0; x < options.heightSamples; x++)
				{
					const Position column = GetPosition(tileX * cells + x, totalX, picture.width);

					const auto GetRowValue = [&](size_t y)
						{
							const double low = picture.values[y * picture.width + column.low];
							const double high = picture.values[y * picture.width + column.high];

							return low + (high - low) * column.fraction;
						};

					const double low = GetRowValue(row.low);
					const double value = low + (GetRowValue(row.high) - low) * row.fraction;

					tile.heights[size_t{ z } * options.heightSamples + x] = static_cast<std::uint16_t>(value + 0.5);
				}
			}
		}

	return tiles;
}

std::vector<std::filesystem::path> TerrainImport::WriteTiles(const std::filesystem::path& picture, const std::filesystem::path& folder, const Options& options)
{
	const std::vector<TerrainTileData> tiles = MakeTiles(picture, options);

	std::vector<std::filesystem::path> files;

	for (size_t i = 0; i < tiles.size(); i++)
	{
		std::filesystem::path name = picture.stem();
		name += std::format("_{}_{}.terrain", i % options.tilesX, i / options.tilesX);

		files.push_back(folder / name);
		TerrainFile::Save(files.back(), tiles[i]);
	}

	return files;
}
