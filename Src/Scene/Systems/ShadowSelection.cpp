#include "ShadowSelection.h"

#include <algorithm>
#include <cmath>

namespace
{
	bool IsBefore(const ShadowSelection::Candidate& first, const ShadowSelection::Candidate& second)
	{
		if (first.priority != second.priority)
			return first.priority > second.priority;

		if (first.distance != second.distance)
			return first.distance < second.distance;

		return first.id < second.id;
	}

	bool Replaces(const ShadowSelection::Candidate& challenger, const ShadowSelection::Candidate& held)
	{
		if (challenger.priority != held.priority)
			return challenger.priority > held.priority;

		return challenger.distance < held.distance - ShadowSelection::replaceMargin * std::abs(held.distance);
	}
}

void ShadowSelection::Select(std::span<const Candidate> candidates, std::span<std::uint64_t> slots)
{
	std::vector<Candidate> sorted(candidates.begin(), candidates.end());
	std::sort(sorted.begin(), sorted.end(), IsBefore);

	const auto find = [&](std::uint64_t id) { return std::find_if(sorted.begin(), sorted.end(), [&](const Candidate& candidate) { return candidate.id == id; }); };

	// lights which are gone or stopped casting shadows free their slot
	for (std::uint64_t& slot : slots)
		if (slot != noLight && find(slot) == sorted.end())
			slot = noLight;

	// best lights first, so the first one without a slot is the best challenger
	for (const Candidate& candidate : sorted)
	{
		if (std::find(slots.begin(), slots.end(), candidate.id) != slots.end())
			continue;

		const auto free = std::find(slots.begin(), slots.end(), noLight);

		if (free != slots.end())
		{
			*free = candidate.id;
			continue;
		}

		// the last of the held lights has the lowest bar
		const auto worst = std::max_element(slots.begin(), slots.end(), [&](std::uint64_t first, std::uint64_t second) { return IsBefore(*find(first), *find(second)); });

		if (worst == slots.end() || !Replaces(candidate, *find(*worst)))
			break;

		*worst = candidate.id;
	}
}
