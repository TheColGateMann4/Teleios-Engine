#include "TerrainAssets.h"
#include "Terrain/TerrainFile.h"

#include <filesystem>
#include <map>

namespace
{
	// by the imported file, as ids may repeat between libraries
	template<class T>
	struct Cache
	{
		std::map<std::filesystem::path, std::weak_ptr<const T>> entries;

		template<class Create>
		std::shared_ptr<const T> Get(const std::filesystem::path& file, const Create& create)
		{
			std::erase_if(entries, [](const auto& entry) { return entry.second.expired(); });

			if (const auto found = entries.find(file); found != entries.end())
				return found->second.lock();

			std::shared_ptr<const T> result = create();
			entries.emplace(file, result);

			return result;
		}
	};
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::BuildShape(const TerrainTileData& tile)
{
	tile.Validate();

	return std::make_shared<PhysicsHeightFieldShape>(tile.heightSamples, tile.size, tile.lowestHeight, tile.heightRange, tile.heights, tile.holes);
}

std::shared_ptr<const TerrainTileData> TerrainAssets::GetShared(const AssetLibrary& library, AssetId id)
{
	static Cache<TerrainTileData> cache;

	return cache.Get(library.GetFilePath(id, AssetType::Terrain), [&]()
		{
			return std::make_shared<const TerrainTileData>(TerrainFile::Read(library.Load(id, AssetType::Terrain, TerrainFile::version)));
		});
}

std::shared_ptr<const TerrainTileData> TerrainAssets::GetShared(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return GetShared(library, library.Require(path, AssetType::Terrain));
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::GetSharedShape(const AssetLibrary& library, AssetId id)
{
	static Cache<PhysicsHeightFieldShape> cache;

	return cache.Get(library.GetFilePath(id, AssetType::Terrain), [&]() { return BuildShape(*GetShared(library, id)); });
}

std::shared_ptr<const PhysicsHeightFieldShape> TerrainAssets::GetSharedShape(std::string_view path)
{
	const AssetLibrary& library = AssetLibrary::GetShared();

	return GetSharedShape(library, library.Require(path, AssetType::Terrain));
}
