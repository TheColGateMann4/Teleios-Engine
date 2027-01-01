#pragma once
#include "Navigation/NavigationGeometry.h"
#include "Navigation/NavigationTypes.h"

#include <string>
#include <vector>

// builds the data of one tile. Safe on worker threads, everything it needs is in the input
namespace NavigationTileBuilder
{
	struct Input
	{
		NavigationSettings settings;
		std::int32_t x = 0;
		std::int32_t z = 0;
		std::vector<NavigationGeometry::Part> parts; // of the sources in a fixed order, so that the result is the same each time
		std::vector<NavigationVolume> volumes;
	};

	struct Output
	{
		std::vector<std::uint8_t> data; // of a tile of the library, empty where there is nothing to walk on
		std::string error; // why the tile could not be built
		float milliseconds = 0.0f;
	};

	// how far around a tile its input reaches
	float GetBorder(const NavigationSettings& settings);

	NavigationBounds GetTileBox(const NavigationSettings& settings, std::int32_t x, std::int32_t z);

	// the box of the tile with its border
	NavigationBounds GetInputBox(const NavigationSettings& settings, std::int32_t x, std::int32_t z);

	Output Build(const Input& input);
}
