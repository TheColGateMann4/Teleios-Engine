#include "WorldDescription.h"

#include "Macros/ErrorMacros.h"

#include <cmath>
#include <format>
#include <set>
#include <utility>

void Describe(TypeBuilder<WorldRegionDescription>& type)
{
	type.SetName("WorldRegion");
	type.Field("x", &WorldRegionDescription::x);
	type.Field("z", &WorldRegionDescription::z);
	type.Field("scene", &WorldRegionDescription::scene);
}

void Describe(TypeBuilder<WorldDescription>& type)
{
	type.SetName("World");
	type.Field("regionSize", &WorldDescription::regionSize);
	type.Field("origin", &WorldDescription::origin);
	type.Field("regions", &WorldDescription::regions);
}

void CheckWorldDescription(const WorldDescription& description)
{
	THROW_INTERNAL_ERROR_IF("World: the size of a region has to be a number above 0",
		!std::isfinite(description.regionSize) || description.regionSize <= 0.0f);
	THROW_INTERNAL_ERROR_IF("World: the origin is not finite", !std::isfinite(description.origin.x) || !std::isfinite(description.origin.y));

	std::set<std::pair<int, int>> places;

	for (const WorldRegionDescription& region : description.regions)
	{
		THROW_INTERNAL_ERROR_IF(std::format("World: region {}, {} has no scene", region.x, region.z).c_str(), !region.scene.IsSet());
		THROW_INTERNAL_ERROR_IF(std::format("World: there are two regions at {}, {}", region.x, region.z).c_str(),
			!places.emplace(region.x, region.z).second);
	}
}
