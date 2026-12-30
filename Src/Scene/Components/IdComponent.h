#pragma once
#include "Includes/CppIncludes.h"

#include <cstdint>

struct IdComponent
{
	// saved data
	std::uint64_t id = 0; // increasing, never reused in a run
};
