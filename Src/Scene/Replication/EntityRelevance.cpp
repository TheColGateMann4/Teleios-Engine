#include "EntityRelevance.h"

#include <cmath>

EntityRelevance::EntityRelevance(float visibleDistance, float leaveMargin, float interval)
	:
	m_visibleDistance(visibleDistance),
	m_enterSquared(visibleDistance * visibleDistance),
	m_leaveSquared((visibleDistance + leaveMargin) * (visibleDistance + leaveMargin)),
	m_interval(interval)
{

}

bool EntityRelevance::IsLimited() const
{
	return std::isfinite(m_visibleDistance);
}

bool EntityRelevance::IsNear(float distanceSquared, bool isShown) const
{
	return distanceSquared <= (isShown ? m_leaveSquared : m_enterSquared);
}

EntityRelevance::Due EntityRelevance::Advance(float deltaTime, std::size_t count)
{
	if (count == 0)
	{
		m_due = 0.0;
		return {};
	}

	// after a long frame each is due once, not several times
	m_due = (std::min)(m_due + static_cast<double>(deltaTime) / m_interval * static_cast<double>(count), static_cast<double>(count));

	Due due;
	due.first = m_next % count;
	due.count = static_cast<std::size_t>(m_due);

	m_due -= static_cast<double>(due.count);
	m_next = (due.first + due.count) % count;

	return due;
}
