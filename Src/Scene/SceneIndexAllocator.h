#pragma once
#include "Includes/CppIncludes.h"

#include <queue>

// gives out the indices of objects in per object buffers, such as the transform buffer
class SceneIndexAllocator
{
public:
	// lowest free index
	unsigned int Allocate();

	void Release(unsigned int index);

	// one past the highest used index
	unsigned int GetCount() const;

private:
	std::vector<bool> m_used; // ends with a used index

	// may hold stale indices, which are in use again or not below the count
	std::priority_queue<unsigned int, std::vector<unsigned int>, std::greater<unsigned int>> m_released;
};
