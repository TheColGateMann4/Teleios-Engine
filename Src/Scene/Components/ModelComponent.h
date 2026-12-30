#pragma once
#include "Includes/CppIncludes.h"

// node of a model file
struct ModelComponent
{
	// saved data
	std::string filePath;
	float importScale = 1.0f;
	std::string nodeName;
};
