#pragma once
#include "Scene/Foliage.h"
#include "Terrain/PaintedFoliage.h"

#include <memory>

struct PaintedFoliageState;

// plants painted on the terrain of the same entity, which needs a TerrainComponent. The copies are scattered from the
// maps and the ground while the scene is drawn, and follow changes of both. Drawn as FoliageComponent is
struct PaintedFoliageComponent
{
	// saved data. The distances of each kind replace those of the settings
	FoliageSettings settings;
	std::shared_ptr<const PaintedFoliage> paint; // another one replaces it

	// runtime data of PaintedFoliageSystem
	std::shared_ptr<PaintedFoliageState> state;
};
