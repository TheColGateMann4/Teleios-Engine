// sources which the engine writes itself, in the container of imported files: they are checked and passed on
#include "TypeImporter.h"

#include "Assets/AssetFile.h"
#include "Assets/DataFile.h"
#include "Macros/ErrorMacros.h"
#include "Scene/SceneFile.h"
#include "Terrain/TerrainFile.h"

#include <algorithm>
#include <format>

namespace
{
	// also raise it when more is checked or changed
	constexpr std::uint32_t importerVersion = 1;

	std::vector<std::string> FindDependencies(const std::filesystem::path&, const AssetListEntry&)
	{
		return {};
	}

	// of .terrain files, which have the textures of their layers added to the list
	constexpr std::uint32_t terrainImporterVersion = 2;

	// check throws if the content can't be read to its end, without knowing the types of a game
	template<AssetType type, std::uint32_t version, void (*check)(std::span<const std::byte>)>
	ImportOutput Import(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		THROW_INTERNAL_ERROR_IF(std::format("Files of type {} have no settings: {}", GetAssetTypeName(type), entry.path).c_str(), !entry.settings.empty());

		ImportOutput output;
		output.content = AssetFile::Read(root / entry.path, type, version);

		check(output.content);

		return output;
	}

	template<AssetType type, std::uint32_t version, void (*check)(std::span<const std::byte>)>
	constexpr ObjectSource MakeSource(std::string_view extension)
	{
		return { extension, { type, importerVersion, version, FindDependencies, Import<type, version, check> } };
	}

	void CheckData(std::span<const std::byte> content)
	{
		(void)DataFile::ReadTypeName(content);
	}

	void CheckScene(std::span<const std::byte> content)
	{
		THROW_INTERNAL_ERROR_IF("The file holds a prefab, not a scene", !SceneFile::CheckContent(content));
	}

	void CheckPrefab(std::span<const std::byte> content)
	{
		THROW_INTERNAL_ERROR_IF("The file holds a scene, not a prefab", SceneFile::CheckContent(content));
	}

	// reads the tile completely and tells which textures it uses. The usage follows TerrainPass: color for albedo,
	// data for the others
	ImportOutput ImportTerrain(const std::filesystem::path& root, const AssetListEntry& entry)
	{
		THROW_INTERNAL_ERROR_IF(std::format("Files of type {} have no settings: {}", GetAssetTypeName(AssetType::Terrain), entry.path).c_str(), !entry.settings.empty());

		ImportOutput output;
		output.content = AssetFile::Read(root / entry.path, AssetType::Terrain, TerrainFile::version);

		const TerrainTileData tile = TerrainFile::Read(output.content);

		const auto add = [&output](const std::string& path, bool isData)
			{
				const auto isSame = [&](const ModelTexture& texture) { return texture.path == path && texture.isData == isData; };

				if (!path.empty() && std::ranges::none_of(output.textures, isSame))
					output.textures.push_back({ path, isData });
			};

		for (const TerrainLayer& layer : tile.layers)
		{
			add(layer.albedoTexture, false);
			add(layer.normalTexture, true);
			add(layer.ormTexture, true);
		}

		return output;
	}

	constexpr ObjectSource sources[] =
	{
		MakeSource<AssetType::Data, DataFile::version, CheckData>(".data"),
		MakeSource<AssetType::Scene, SceneFile::version, CheckScene>(".scene"),
		MakeSource<AssetType::Prefab, SceneFile::version, CheckPrefab>(".prefab"),
		{ ".terrain", { AssetType::Terrain, terrainImporterVersion, TerrainFile::version, FindDependencies, ImportTerrain } }
	};
}

std::span<const ObjectSource> GetObjectSources()
{
	return sources;
}
