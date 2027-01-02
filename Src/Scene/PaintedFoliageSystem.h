#pragma once
#include "Scene/ComponentTypes.h"
#include "Scene/Foliage.h"
#include "Scene/SceneTables.h"
#include "Terrain/PaintedFoliage.h"
#include "Terrain/TerrainEditing.h"

#include <memory>
#include <vector>

class Scene;

// painted foliage of a scene: its copies, brushes, and how scene files hold it. No Graphics, main thread only
namespace PaintedFoliageSystem
{
	// one field which is drawn
	struct Field
	{
		std::shared_ptr<const FoliageField> field;
		FoliageSettings settings;
	};

	// scatters what the ground or the maps changed and appends all fields. New components are scattered at once,
	// later changes about 'budget' squares in a call (at least one of each component), the rest follows in the next ones
	void Collect(Scene& scene, std::vector<Field>& fields, size_t budget = 16);

	// brush on the maps of one kind on all tiles which have it under the brush: 'amount' of the full density at the
	// middle of the brush, negative erases. Returns the number of changed texels
	size_t Paint(Scene& scene, const TerrainBrush& brush, const std::string& kind, float amount);
}

// a kind, shared by the tiles which have it
struct FoliageKindTable
{
	using Type = FoliagePaintKind;
	static constexpr const char* name = "foliageKinds";

	static void Write(SceneTableWriter& context, const FoliagePaintKind& kind);
	static std::shared_ptr<FoliagePaintKind> Read(SceneTableReader& context);
};

// the kinds and maps of one tile
struct PaintedFoliageTable
{
	using Type = PaintedFoliage;
	static constexpr const char* name = "paintedFoliage";

	static void Write(SceneTableWriter& context, const PaintedFoliage& paint);
	static std::shared_ptr<PaintedFoliage> Read(SceneTableReader& context);
};

ComponentType CreatePaintedFoliageComponentType();
