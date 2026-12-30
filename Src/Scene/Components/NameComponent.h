#pragma once
#include "Includes/CppIncludes.h"

struct NameComponent
{
	// saved data
	std::string name;
	unsigned int index = 0; // for the "(1)" suffix of repeated names
};
