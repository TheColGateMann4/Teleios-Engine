#pragma once
#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cstdint>

class DescriptorAllocator
{
public:
	void Initialize(unsigned int initialCapacity)
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to initialize DescriptorAllocator twice", m_initialized);
		THROW_INTERNAL_ERROR_IF("Initial capacity of DescriptorAllocator cannot be zero", initialCapacity == 0);

		m_capacity = initialCapacity;
		m_allocated.assign(initialCapacity, 0);
		m_initialized = true;
	}

	void RequestMoreSpace(unsigned int space = 1)
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to request space before DescriptorAllocator was initialized", !m_initialized);

		m_reserved += space;
	}

	unsigned int Allocate()
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to allocate before DescriptorAllocator was initialized", !m_initialized);

		unsigned int index = 0;
		if (!m_freeList.empty())
		{
			index = m_freeList.back();
			m_freeList.pop_back();
		}
		else
		{
			THROW_INTERNAL_ERROR_IF("DescriptorAllocator ran out of capacity", m_nextHandleIndex >= m_capacity);

			index = m_nextHandleIndex;
			m_nextHandleIndex++;
		}

		m_allocated[index] = 1;

		if (m_reserved > 0)
			m_reserved--;

		return index;
	}

	void Free(unsigned int index)
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to free a descriptor before DescriptorAllocator was initialized", !m_initialized);
		THROW_INTERNAL_ERROR_IF("Tried to free a descriptor index that was never allocated", index >= m_nextHandleIndex);
		THROW_INTERNAL_ERROR_IF("Tried to free a descriptor index that is already free", !m_allocated[index]);

		m_allocated[index] = 0;
		m_freeList.push_back(index);
	}

	bool NeedsGrowth() const
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to check growth before DescriptorAllocator was initialized", !m_initialized);

		const unsigned int spare = (m_capacity - m_nextHandleIndex) + static_cast<unsigned int>(m_freeList.size());
		return m_reserved > spare;
	}

	unsigned int ComputeNewCapacity(unsigned int minGrowthChunk) const
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to compute capacity before DescriptorAllocator was initialized", !m_initialized);

		const unsigned int live = m_nextHandleIndex - static_cast<unsigned int>(m_freeList.size());
		const unsigned int needed = live + m_reserved;
		return std::max(m_capacity * 2, needed + minGrowthChunk);
	}

	void GrowTo(unsigned int newCapacity)
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to grow DescriptorAllocator before it was initialized", !m_initialized);
		THROW_INTERNAL_ERROR_IF("New capacity must be greater than current capacity", newCapacity <= m_capacity);

		m_capacity = newCapacity;
		m_allocated.resize(m_capacity, 0);
	}

	template<class Callback>
	void ForEachLiveRange(Callback&& callback) const
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to iterate live ranges before DescriptorAllocator was initialized", !m_initialized);

		unsigned int index = 0;
		while (index < m_nextHandleIndex)
		{
			while (index < m_nextHandleIndex && m_allocated[index] == 0)
				index++;

			if (index >= m_nextHandleIndex)
				break;

			const unsigned int startIndex = index;
			while (index < m_nextHandleIndex && m_allocated[index] == 1)
				index++;

			callback(startIndex, index - startIndex);
		}
	}

public:
	unsigned int GetCapacity() const noexcept
	{
		return m_capacity;
	}

	unsigned int GetNextHandleIndex() const noexcept
	{
		return m_nextHandleIndex;
	}

	unsigned int GetLiveCount() const noexcept
	{
		return m_nextHandleIndex - static_cast<unsigned int>(m_freeList.size());
	}

	unsigned int GetReservedCount() const noexcept
	{
		return m_reserved;
	}

	bool IsInitialized() const noexcept
	{
		return m_initialized;
	}

	bool IsAllocated(unsigned int index) const
	{
		THROW_OBJECT_STATE_ERROR_IF("Tried to query DescriptorAllocator before it was initialized", !m_initialized);
		THROW_INTERNAL_ERROR_IF("Descriptor index out of bounds", index >= m_capacity);

		return m_allocated[index] != 0;
	}

private:
	std::vector<std::uint8_t> m_allocated;
	std::vector<unsigned int> m_freeList;
	unsigned int m_capacity = 0;
	unsigned int m_reserved = 0;
	unsigned int m_nextHandleIndex = 0;
	bool m_initialized = false;
};
