#include "RenderViewSelection.h"

#include <algorithm>

std::vector<size_t> RenderViewSelection::Select(const std::vector<Candidate>& candidates, std::uint64_t frame, size_t maxViews)
{
	std::vector<size_t> result;

	for (size_t i = 0; i < candidates.size(); i++)
	{
		const Candidate& candidate = candidates[i];

		if (!candidate.lastUpdate || frame - *candidate.lastUpdate >= std::max(candidate.updateInterval, 1u))
			result.push_back(i);
	}

	// an empty optional is smaller than every frame
	std::ranges::sort(result, [&](size_t first, size_t second)
		{
			const Candidate& a = candidates[first];
			const Candidate& b = candidates[second];

			if (a.lastUpdate != b.lastUpdate)
				return a.lastUpdate < b.lastUpdate;

			// the ids alone would let the same cameras win every time
			if (a.lastPlace != b.lastPlace)
				return a.lastPlace < b.lastPlace;

			return a.id < b.id;
		});

	result.resize(std::min(result.size(), maxViews));

	return result;
}
