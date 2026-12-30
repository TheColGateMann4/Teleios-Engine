#pragma once
#include "Includes/CppIncludes.h"

struct MaterialComponent
{
	// saved data
	std::vector<std::string> materials; // names registered with Scene::AddMaterial, one for each mesh
};
