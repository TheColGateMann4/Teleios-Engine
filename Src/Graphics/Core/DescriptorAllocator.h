#pragma once
#include <vector>

// bookkeeping of the slots of a descriptor heap. Holds no D3D objects, so it can be tested without a GPU
class DescriptorAllocator
{
public:
	DescriptorAllocator(unsigned int capacity = 0, unsigned int margin = 0);

public:
	// announces allocations which will happen later
	void Request(unsigned int count = 1);

	// reuses freed slots first, reduces the outstanding requests
	unsigned int Allocate();

	void Free(unsigned int index);

public:
	bool NeedsGrowth() const;

	// room for all requests and the margin, at least double the current capacity when growth is needed
	unsigned int GetNeededCapacity() const;

	void SetCapacity(unsigned int capacity);

	unsigned int GetCapacity() const;

	unsigned int GetRequestedCount() const;

	// all slots ever allocated are below this index
	unsigned int GetEndIndex() const;

private:
	unsigned int GetFreeCount() const;

private:
	unsigned int m_capacity = 0;
	unsigned int m_margin = 0;
	unsigned int m_requested = 0;
	unsigned int m_nextIndex = 0;
	std::vector<unsigned int> m_freeList;
};
