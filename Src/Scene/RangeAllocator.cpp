#include "RangeAllocator.h"

#include "Macros/ErrorMacros.h"

unsigned int RangeAllocator::Allocate(unsigned int count)
{
	THROW_INTERNAL_ERROR_IF("Tried to allocate an empty range", count == 0);

	for (auto it = m_free.begin(); it != m_free.end(); ++it)
	{
		const auto [offset, size] = *it;

		if (size < count)
			continue;

		m_free.erase(it);

		if (size > count)
			m_free.emplace(offset + count, size - count);

		return offset;
	}

	const unsigned int offset = m_end;
	m_end += count;

	return offset;
}

void RangeAllocator::Free(unsigned int offset, unsigned int count)
{
	THROW_INTERNAL_ERROR_IF("Tried to free a range which isn't used", count == 0 || offset + count > m_end);

	auto next = m_free.lower_bound(offset);

	THROW_INTERNAL_ERROR_IF("Tried to free a range twice", next != m_free.end() && next->first < offset + count);

	// merging with the free ranges around it
	if (next != m_free.end() && next->first == offset + count)
	{
		count += next->second;
		next = m_free.erase(next);
	}

	if (next != m_free.begin())
	{
		const auto previous = std::prev(next);

		THROW_INTERNAL_ERROR_IF("Tried to free a range twice", previous->first + previous->second > offset);

		if (previous->first + previous->second == offset)
		{
			offset = previous->first;
			count += previous->second;
			m_free.erase(previous);
		}
	}

	if (offset + count == m_end)
		m_end = offset;
	else
		m_free.emplace(offset, count);
}

unsigned int RangeAllocator::GetEnd() const
{
	return m_end;
}
