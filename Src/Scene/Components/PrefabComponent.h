#pragma once
#include "Includes/CppIncludes.h"
#include "Assets/AssetPath.h"

// of the root of an instance of a prefab which comes from a file, see Prefab.h
struct PrefabComponent
{
	// saved data
	AssetPath prefab;
};
