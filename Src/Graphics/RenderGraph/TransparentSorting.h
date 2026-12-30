#pragma once
#include "Includes/CppIncludes.h"

// order of the instances of transparent objects, which have to be blended far to near
namespace TransparentSorting
{
	struct Instance
	{
		float distance; // to the camera, only compared, so the squared one does too
		unsigned int sceneIndex;
		unsigned int jobIndex;
	};

	// instances next to each other which one instanced draw can draw
	struct Run
	{
		unsigned int jobIndex;
		unsigned int first; // index into the sorted instances
		unsigned int count;
	};

	// sorts the instances far to near, ties by scene index and then by job, and merges neighbours of the same job
	void Sort(std::vector<Instance>& instances, std::vector<Run>& runs);
}
