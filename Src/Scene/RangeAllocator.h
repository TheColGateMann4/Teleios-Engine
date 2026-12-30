#pragma once
#include "Includes/CppIncludes.h"

#include <map>

// elements [begin, end) of a buffer
struct ElementRange
{
	unsigned int begin = 0;
	unsigned int end = 0;
};

// gives out contiguous ranges of a buffer, the first free one which is large enough
class RangeAllocator
{
public:
	// first element of the range, count has to be above 0
	unsigned int Allocate(unsigned int count);

	// takes exactly a range which was allocated
	void Free(unsigned int offset, unsigned int count);

	// one past the highest used element
	unsigned int GetEnd() const;

private:
	std::map<unsigned int, unsigned int> m_free; // offset and size, below the end and not adjacent to each other
	unsigned int m_end = 0;
};
