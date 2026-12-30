#pragma once
#include "Includes/CppIncludes.h"

// work of the geometry passes in one frame
struct DrawStatistics
{
	size_t jobs = 0; // groups of alike meshes, over all passes
	size_t draws = 0; // instanced draws
	size_t instances = 0; // meshes drawn by them
};
