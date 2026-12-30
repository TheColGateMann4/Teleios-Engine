#include "SceneIndexAllocator.h"

#include "Macros/ErrorMacros.h"

unsigned int SceneIndexAllocator::Allocate()
{
	while (!m_released.empty())
	{
		const unsigned int index = m_released.top();

		// the lowest one is past the end, so all others are too
		if (index >= m_used.size())
		{
			m_released = {};
			break;
		}

		m_released.pop();

		if (!m_used[index])
		{
			m_used[index] = true;
			return index;
		}
	}

	m_used.push_back(true);

	return static_cast<unsigned int>(m_used.size() - 1);
}

void SceneIndexAllocator::Release(unsigned int index)
{
	THROW_INTERNAL_ERROR_IF("Tried to release a scene index which isn't used", index >= m_used.size() || !m_used[index]);

	m_used[index] = false;
	m_released.push(index);

	while (!m_used.empty() && !m_used.back())
		m_used.pop_back();
}

unsigned int SceneIndexAllocator::GetCount() const
{
	return static_cast<unsigned int>(m_used.size());
}
