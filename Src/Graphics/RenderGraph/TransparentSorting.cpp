#include "TransparentSorting.h"

#include <algorithm>

void TransparentSorting::Sort(std::vector<Instance>& instances, std::vector<Run>& runs)
{
	// meshes of one entity share the scene index and the distance, the job keeps their order the same every frame
	std::ranges::sort(instances, [](const Instance& first, const Instance& second)
		{
			if (first.distance != second.distance)
				return first.distance > second.distance;

			if (first.sceneIndex != second.sceneIndex)
				return first.sceneIndex < second.sceneIndex;

			return first.jobIndex < second.jobIndex;
		});

	runs.clear();

	for (unsigned int i = 0; i < instances.size(); i++)
	{
		if (!runs.empty() && runs.back().jobIndex == instances[i].jobIndex)
			runs.back().count++;
		else
			runs.push_back({ instances[i].jobIndex, i, 1 });
	}
}
