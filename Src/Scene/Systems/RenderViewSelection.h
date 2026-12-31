#pragma once
#include "Includes/CppIncludes.h"

// which cameras with a render texture are drawn in a frame, without anything which needs a GPU
namespace RenderViewSelection
{
	struct Candidate
	{
		std::uint64_t id = 0;
		unsigned int updateInterval = 1; // in frames, 0 counts as 1
		std::optional<std::uint64_t> lastUpdate; // frame it was drawn in, without one it never was
		size_t lastPlace = 0; // in the result of that frame
	};

	// indices of at most maxViews candidates which are due. Those which were never drawn come first, then the ones
	// drawn longest ago, so that more cameras than views take turns. Of those drawn in one frame the one which came
	// first in its result goes first, then the lower id
	std::vector<size_t> Select(const std::vector<Candidate>& candidates, std::uint64_t frame, size_t maxViews);
}
