#include "NavigationTypes.h"

#include "Assets/AssetFile.h"
#include "Macros/ErrorMacros.h"

#include <cmath>
#include <cstring>

namespace
{
	// raise when the same input gives other tiles than before
	constexpr std::uint32_t builderVersion = 1;

	bool IsPositive(float value)
	{
		return std::isfinite(value) && value > 0.0f;
	}
}

void NavigationSettings::Validate() const
{
	THROW_INTERNAL_ERROR_IF("Sizes of navigation settings have to be positive", !IsPositive(agentRadius) || !IsPositive(agentHeight)
		|| !IsPositive(cellSize) || !IsPositive(cellHeight) || !IsPositive(tileSize) || !IsPositive(maxEdgeError) || !IsPositive(maxHeightError)
		|| !(heightSampleDistance >= 0.9f * cellSize && std::isfinite(heightSampleDistance)));
	THROW_INTERNAL_ERROR_IF("The step height and region area of navigation settings can't be negative",
		!(stepHeight >= 0.0f) || !(minRegionArea >= 0.0f) || !(minRegionArea < 1e6f));
	THROW_INTERNAL_ERROR_IF("The slope of navigation settings has to be from 0 to less than 90 degrees", !(maxSlope >= 0.0f && maxSlope < 90.0f));

	const float cells = tileSize / cellSize;

	THROW_INTERNAL_ERROR_IF("The tile size has to be a whole number of cells, from 8 to 1024", !(cells >= 8.0f && cells <= 1024.0f)
		|| std::fabs(cells - std::round(cells)) > 0.001f);
	THROW_INTERNAL_ERROR_IF("The agent is too large or too small for its cells", agentRadius / cellSize > 64.0f
		|| agentHeight / cellHeight > 250.0f || agentHeight < 3.0f * cellHeight || stepHeight >= agentHeight);
	THROW_INTERNAL_ERROR_IF("A navigation mesh can have from 1 to 32768 tiles", maxTiles < 1 || maxTiles > 32768);
}

std::uint64_t NavigationSettings::GetChecksum() const
{
	const float values[] = { agentRadius, agentHeight, stepHeight, maxSlope, cellSize, cellHeight, tileSize, minRegionArea, maxEdgeError,
		heightSampleDistance, maxHeightError };

	std::byte bytes[sizeof(values) + 2 * sizeof(std::uint32_t)];
	std::memcpy(bytes, values, sizeof(values));
	std::memcpy(bytes + sizeof(values), &layerMask, sizeof(layerMask));
	std::memcpy(bytes + sizeof(values) + sizeof(layerMask), &builderVersion, sizeof(builderVersion));

	return AssetFile::Hash(bytes);
}

bool NavigationVolume::operator==(const NavigationVolume& other) const
{
	return std::memcmp(this, &other, offsetof(NavigationVolume, area)) == 0 && area == other.area;
}
