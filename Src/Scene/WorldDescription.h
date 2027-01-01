#pragma once
#include "Includes/DirectXIncludes.h"
#include "Assets/AssetReference.h"
#include "Serialization/TypeDescription.h"

#include <vector>

// one square of the grid of a world. Its scene holds world positions
struct WorldRegionDescription
{
	int x = 0;
	int z = 0;
	AssetReference<AssetType::Scene> scene;
};

// a large map as a grid of square regions, each with a scene file of its own. Kept in a .data definition, see DataFile.
// WorldStreaming loads the regions
struct WorldDescription
{
	float regionSize = 256.0f; // metres
	DirectX::XMFLOAT2 origin = { 0.0f, 0.0f }; // world x and z of the corner of region 0, 0, with the smallest x and z
	std::vector<WorldRegionDescription> regions;
};

void Describe(TypeBuilder<WorldRegionDescription>& type);
void Describe(TypeBuilder<WorldDescription>& type);

// throws with the reason for a size which is not finite and above 0, an origin which is not finite,
// a region without a scene and two regions at the same place
void CheckWorldDescription(const WorldDescription& description);
