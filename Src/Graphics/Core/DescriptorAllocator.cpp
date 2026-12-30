#include "Graphics/Core/DescriptorAllocator.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

DescriptorAllocator::DescriptorAllocator(unsigned int capacity, unsigned int margin)
	:
	m_capacity(capacity),
	m_margin(margin)
{

}

void DescriptorAllocator::Request(unsigned int count)
{
	m_requested += count;
}

unsigned int DescriptorAllocator::Allocate()
{
	unsigned int index = 0;

	if (!m_freeList.empty())
	{
		index = m_freeList.back();
		m_freeList.pop_back();
	}
	else
	{
		THROW_INTERNAL_ERROR_IF("Tried to get descriptor handle out of bounds", m_nextIndex >= m_capacity);

		index = m_nextIndex;
		m_nextIndex++;
	}

	// some descriptors are allocated without a request
	if (m_requested > 0)
		m_requested--;

	return index;
}

void DescriptorAllocator::Free(unsigned int index)
{
	THROW_INTERNAL_ERROR_IF("Tried to free a descriptor index that was never allocated", index >= m_nextIndex);

	m_freeList.push_back(index);
}

bool DescriptorAllocator::NeedsGrowth() const
{
	return GetFreeCount() < m_requested + m_margin;
}

unsigned int DescriptorAllocator::GetNeededCapacity() const
{
	if (!NeedsGrowth())
		return m_capacity;

	const unsigned int usedCount = m_capacity - GetFreeCount();

	return std::max(m_capacity * 2, usedCount + m_requested + m_margin);
}

void DescriptorAllocator::SetCapacity(unsigned int capacity)
{
	THROW_INTERNAL_ERROR_IF("Descriptor capacity can't be smaller than the used range", capacity < m_nextIndex);

	m_capacity = capacity;
}

unsigned int DescriptorAllocator::GetCapacity() const
{
	return m_capacity;
}

unsigned int DescriptorAllocator::GetRequestedCount() const
{
	return m_requested;
}

unsigned int DescriptorAllocator::GetEndIndex() const
{
	return m_nextIndex;
}

unsigned int DescriptorAllocator::GetFreeCount() const
{
	return m_capacity - m_nextIndex + static_cast<unsigned int>(m_freeList.size());
}
