#pragma once
#include "Physics/PhysicsShape.h"
#include "Scene/SceneTables.h"
#include "Terrain/TerrainTileData.h"

// how scene and prefab files hold terrain

// a tile of a TerrainComponent, or of a body whose shape is its height field. One of an unchanged asset is saved as a
// reference to it, another one with its content, once however many refer to it
struct TerrainTileTable
{
	using Type = TerrainTileData;
	static constexpr const char* name = "terrainTiles";

	static void Write(SceneTableWriter& context, const TerrainTileData& tile);
	// the object is only ever used as a constant one, a tile of an asset is the shared one
	static std::shared_ptr<TerrainTileData> Read(SceneTableReader& context);
	static void Collect(ObjectReader& reader, PreparationNeeds& needs);
};

// a height field shape which belongs to no tile, with its own data
struct HeightFieldTable
{
	using Type = PhysicsHeightFieldShape;
	static constexpr const char* name = "heightFields";

	static void Write(SceneTableWriter& context, const PhysicsHeightFieldShape& shape);
	static std::shared_ptr<PhysicsHeightFieldShape> Read(SceneTableReader& context);
};

ComponentType CreateTerrainComponentType();
