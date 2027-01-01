#pragma once
#include "Terrain/TerrainLod.h"

// how all terrain of a scene is drawn
struct TerrainSettings
{
	// range of the finest level of detail in nodes of that level, at least TerrainLod::minLevelDistance
	float levelDistance = TerrainLod::defaultLevelDistance;
	bool castsShadows = true;

	// views for debugging
	bool showLevels = false; // a color for each level of detail
	bool showWireframe = false; // the edges of the drawn triangles
};

// of the last drawn frame
struct TerrainStatistics
{
	unsigned int tiles = 0;
	unsigned int nodes = 0; // of the camera
	unsigned int draws = 0;
	unsigned int shadowViews = 0; // which were drawn again
	unsigned int shadowNodes = 0;
	float lastTileMilliseconds = 0.0f; // main thread time of the last tile which got its textures
	float longestTileMilliseconds = 0.0f;
	unsigned int changedTiles = 0; // which uploaded a change in that frame
	float lastChangeMilliseconds = 0.0f; // main thread time of the changes of the last frame which had any
};
