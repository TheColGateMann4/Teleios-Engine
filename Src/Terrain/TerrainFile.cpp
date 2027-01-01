#include "TerrainFile.h"
#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <cstring>

namespace
{
	struct SavedLayer : TerrainLayer {};

	struct SavedTile
	{
		float size = 0.0f;
		std::uint32_t heightSamples = 0;
		float lowestHeight = 0.0f;
		float heightRange = 0.0f;
		std::uint32_t weightResolution = 0;
		std::vector<SavedLayer> layers;
	};

	void Describe(TypeBuilder<SavedLayer>& type)
	{
		type.SetName("TerrainLayer");
		type.Field("name", &TerrainLayer::name);
		type.Field("albedoTexture", &TerrainLayer::albedoTexture);
		type.Field("normalTexture", &TerrainLayer::normalTexture);
		type.Field("ormTexture", &TerrainLayer::ormTexture);
		type.Field("repeatSize", &TerrainLayer::repeatSize);
		type.Field("tint", &TerrainLayer::tint);
		type.Field("hidesRepetition", &TerrainLayer::hidesRepetition);
	}

	void Describe(TypeBuilder<SavedTile>& type)
	{
		type.SetName("TerrainTile");
		type.Field("size", &SavedTile::size);
		type.Field("heightSamples", &SavedTile::heightSamples);
		type.Field("lowestHeight", &SavedTile::lowestHeight);
		type.Field("heightRange", &SavedTile::heightRange);
		type.Field("weightResolution", &SavedTile::weightResolution);
		type.Field("layers", &SavedTile::layers);
	}

	[[noreturn]] void Fail(const std::string& reason)
	{
		THROW_INTERNAL_ERROR(("Terrain content: " + reason).c_str());
	}

	void Check(bool isRight, const char* reason)
	{
		if (!isRight)
			Fail(reason);
	}

	template<class T>
	void WriteBlock(PacketWriter& writer, const std::vector<T>& values)
	{
		writer.Write(static_cast<std::uint32_t>(values.size()));
		writer.WriteBytes(std::as_bytes(std::span(values)));
	}

	template<class T>
	void ReadBlock(PacketReader& reader, std::vector<T>& values)
	{
		// checked against what is left before the memory is allocated
		const std::uint32_t count = reader.ReadCount(sizeof(T));
		const std::span<const std::byte> bytes = reader.ReadBytes(count * sizeof(T));

		Check(reader.IsValid(), "a block is cut off");

		values.resize(count);

		if (count != 0)
			std::memcpy(values.data(), bytes.data(), bytes.size());
	}
}

std::vector<std::byte> TerrainFile::Write(const TerrainTileData& tile)
{
	tile.Validate();

	TerrainTileData normalized = tile;
	normalized.NormalizeWeights();

	SavedTile saved{ tile.size, tile.heightSamples, tile.lowestHeight, tile.heightRange, tile.weightResolution, {} };

	for (const TerrainLayer& layer : tile.layers)
		saved.layers.push_back({ layer });

	ObjectWriter writer;
	writer.Write(saved);

	PacketWriter& values = writer.GetValues();
	WriteBlock(values, normalized.heights);
	WriteBlock(values, normalized.weights);
	WriteBlock(values, normalized.holes);

	return writer.Finish();
}

TerrainTileData TerrainFile::Read(std::span<const std::byte> content)
{
	ObjectReader reader(content);
	SavedTile saved;

	Check(reader.Read(saved), "the structure is damaged");

	if (!reader.GetIssues().empty())
		Fail(reader.GetIssues().front());

	TerrainTileData tile;
	tile.size = saved.size;
	tile.heightSamples = saved.heightSamples;
	tile.lowestHeight = saved.lowestHeight;
	tile.heightRange = saved.heightRange;
	tile.weightResolution = saved.weightResolution;
	tile.layers.assign(saved.layers.begin(), saved.layers.end());

	PacketReader& values = reader.GetValues();
	ReadBlock(values, tile.heights);
	ReadBlock(values, tile.weights);
	ReadBlock(values, tile.holes);

	Check(values.IsValid() && values.IsAtEnd(), "the size of the content is wrong");

	tile.Validate();

	return tile;
}

void TerrainFile::Save(const std::filesystem::path& path, const TerrainTileData& tile)
{
	AssetFile::Write(path, AssetType::Terrain, version, Write(tile));
}

TerrainTileData TerrainFile::ReadSource(const std::filesystem::path& path)
{
	const std::vector<std::byte> content = AssetFile::Read(path, AssetType::Terrain, version);

	return Read(content);
}

TerrainTileData TerrainFile::Load(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return Read(library.Load(library.Require(path, AssetType::Terrain), AssetType::Terrain, version));
}
