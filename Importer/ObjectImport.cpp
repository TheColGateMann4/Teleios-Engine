// sources which the engine writes itself, in the container of imported files: they are checked and passed on
#include "TypeImporter.h"

#include "Assets/AssetFile.h"
#include "Assets/DataFile.h"
#include "Macros/ErrorMacros.h"
#include "Scene/SceneFile.h"
#include "Terrain/TerrainFile.h"

#include <format>

namespace
{
	// also raise it when more is checked or changed
	constexpr std::uint32_t importerVersion = 1;

	std::vector<std::string> FindDependencies(const std::filesystem::path&, const AssetListEntry&)
	{
		return {};
	}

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

	void CheckTerrain(std::span<const std::byte> content)
	{
		(void)TerrainFile::Read(content);
	}

	constexpr ObjectSource sources[] =
	{
		MakeSource<AssetType::Data, DataFile::version, CheckData>(".data"),
		MakeSource<AssetType::Scene, SceneFile::version, CheckScene>(".scene"),
		MakeSource<AssetType::Prefab, SceneFile::version, CheckPrefab>(".prefab"),
		MakeSource<AssetType::Terrain, TerrainFile::version, CheckTerrain>(".terrain")
	};
}

std::span<const ObjectSource> GetObjectSources()
{
	return sources;
}
