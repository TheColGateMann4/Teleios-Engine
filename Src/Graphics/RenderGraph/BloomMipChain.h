#pragma once
#include <algorithm>

// sizes of the targets of BloomPass. Level 1 is half of the window, each further one half of the one before
namespace BloomMipChain
{
	static constexpr unsigned int maxLevels = 6;

	inline unsigned int GetSize(unsigned int windowSize, unsigned int level)
	{
		return std::max(windowSize >> level, 1u);
	}

	// levels below 2 pixels add nothing, but there is always one
	inline unsigned int GetLevelCount(unsigned int width, unsigned int height)
	{
		unsigned int count = 1;

		while (count < maxLevels && std::min(GetSize(width, count + 1), GetSize(height, count + 1)) >= 2)
			count++;

		return count;
	}
}
