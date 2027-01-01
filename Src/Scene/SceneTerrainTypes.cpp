#include "SceneTerrainTypes.h"

#include "Macros/ErrorMacros.h"
#include "Scene/PreparationNeeds.h"
#include "Scene/SceneAssets.h"
#include "Scene/SceneContent.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainFile.h"

#include "Components/TerrainComponent.h"

#include <format>

namespace
{
	struct SavedTerrainTile
	{
		AssetPath asset; // empty if the content follows
	};

	struct SavedHeightField
	{
		std::uint32_t samples = 0;
		float size = 0.0f;
		float lowestHeight = 0.0f;
		float heightRange = 0.0f;
	};

	// component
	struct SavedTerrain
	{
		std::uint32_t tile = SceneTables::noIndex;
	};

	void Describe(TypeBuilder<SavedTerrainTile>& type)
	{
		type.SetName("TerrainTileReference");
		type.Field("asset", &SavedTerrainTile::asset);
	}

	void Describe(TypeBuilder<SavedHeightField>& type)
	{
		type.SetName("HeightField");
		type.Field("samples", &SavedHeightField::samples);
		type.Field("size", &SavedHeightField::size);
		type.Field("lowestHeight", &SavedHeightField::lowestHeight);
		type.Field("heightRange", &SavedHeightField::heightRange);
	}

	void Describe(TypeBuilder<SavedTerrain>& type)
	{
		type.SetName("Terrain");
		type.Field("tile", &SavedTerrain::tile);
	}

	bool IsAsset(const SavedTerrainTile& saved)
	{
		return saved.asset.id != 0 || !saved.asset.path.empty();
	}
}

void TerrainTileTable::Write(SceneTableWriter& context, const TerrainTileData& tile)
{
	SavedTerrainTile saved;

	if (const std::optional<TerrainAssets::Origin> origin = TerrainAssets::FindOrigin(tile))
	{
		saved.asset = context.tables.GetAssets().Save(origin->path, AssetType::Terrain);

		// not an asset of this library
		if (saved.asset.id == 0)
			saved.asset = {};
	}

	context.writer.Write(saved);

	if (!IsAsset(saved))
		SceneTables::WriteBlock(context.writer.GetValues(), TerrainFile::Write(tile));
}

std::shared_ptr<TerrainTileData> TerrainTileTable::Read(SceneTableReader& context)
{
	SavedTerrainTile saved;
	context.ReadObject(saved);

	if (!IsAsset(saved))
		return std::make_shared<TerrainTileData>(TerrainFile::Read(SceneTables::ReadBlock<std::byte>(context.reader.GetValues())));

	const std::optional<std::string> path = context.assets.Find(saved.asset, AssetType::Terrain);

	if (!path)
	{
		context.Refuse(std::format("the terrain {} is not imported", saved.asset.path));

		return nullptr;
	}

	try
	{
		const AssetLibrary& library = *context.assets.GetLibrary();

		return std::const_pointer_cast<TerrainTileData>(TerrainAssets::GetShared(library, library.Require(*path, AssetType::Terrain)));
	}
	catch (...)
	{
		context.Refuse(std::format("the terrain {} can't be loaded: {}", *path, SceneContent::GetExceptionReason()));

		return nullptr;
	}
}

void TerrainTileTable::Collect(ObjectReader& reader, PreparationNeeds& needs)
{
	SavedTerrainTile saved;

	THROW_INTERNAL_ERROR_IF("A table of the scene is damaged", !reader.Read(saved));

	if (IsAsset(saved))
		needs.terrains.insert(needs.assets.Resolve(saved.asset, AssetType::Terrain));
	else
		SceneTables::ReadBlock<std::byte>(reader.GetValues());
}

void HeightFieldTable::Write(SceneTableWriter& context, const PhysicsHeightFieldShape& shape)
{
	context.writer.Write(SavedHeightField{ shape.GetSamplesPerSide(), shape.GetSize(), shape.GetLowestHeight(), shape.GetHeightRange() });

	SceneTables::WriteBlock(context.writer.GetValues(), shape.GetHeights());
	SceneTables::WriteBlock(context.writer.GetValues(), shape.GetHoles());
}

std::shared_ptr<PhysicsHeightFieldShape> HeightFieldTable::Read(SceneTableReader& context)
{
	SavedHeightField saved;
	context.ReadObject(saved);

	const std::vector<std::uint16_t> heights = SceneTables::ReadBlock<std::uint16_t>(context.reader.GetValues());
	const std::vector<std::uint8_t> holes = SceneTables::ReadBlock<std::uint8_t>(context.reader.GetValues());

	try
	{
		return std::make_shared<PhysicsHeightFieldShape>(saved.samples, saved.size, saved.lowestHeight, saved.heightRange, heights, holes);
	}
	catch (...)
	{
		context.Refuse(SceneContent::GetExceptionReason());

		return nullptr;
	}
}

ComponentType CreateTerrainComponentType()
{
	ComponentType type;
	type.name = GetType<SavedTerrain>().GetName();

	type.has = [](const Registry& registry, Entity entity) { return registry.Has<TerrainComponent>(entity); };

	type.canWrite = [](ComponentSaveContext& context, Entity entity)
		{
			if (context.scene.GetRegistry().Get<TerrainComponent>(entity).tile != nullptr)
				return true;

			context.issues.push_back(std::format("Entity {}: TerrainComponent has no tile and is not saved", context.scene.GetDisplayName(entity)));

			return false;
		};

	type.write = [](ComponentSaveContext& context, Entity entity)
		{
			SavedTerrain saved;
			saved.tile = context.tables.Add<TerrainTileTable>(context.scene.GetRegistry().Get<TerrainComponent>(entity).tile);

			context.writer.Write(saved);
		};

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedTerrain saved;
			const size_t issueCount = context.reader.GetIssues().size();

			THROW_INTERNAL_ERROR_IF("A component is damaged", !context.reader.Read(saved));

			if (context.reader.GetIssues().size() != issueCount)
			{
				context.Report(entity, "TerrainComponent", context.reader.GetIssues()[issueCount]);
				return;
			}

			const SceneTableEntry& entry = context.tables.Get<TerrainTileTable>(saved.tile);

			if (entry.object == nullptr)
			{
				context.Report(entity, "TerrainComponent", entry.problem);
				return;
			}

			THROW_INTERNAL_ERROR_IF("An entity has a component twice", context.scene.GetRegistry().Has<TerrainComponent>(entity));

			context.scene.AddTerrain(entity, std::static_pointer_cast<const TerrainTileData>(entry.object));
		};

	return type;
}
