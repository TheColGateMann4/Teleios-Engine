#pragma once
#include "Includes/CppIncludes.h"

// decides which entities are near enough for a connection and which connections are due. Knows no network or scene
class EntityRelevance
{
public:
	// connections which are due, from first on. Continues at the start behind the last one
	struct Due
	{
		std::size_t first = 0;
		std::size_t count = 0;
	};

public:
	// an entity comes in at visibleDistance, which may be infinite, and leaves leaveMargin behind it
	EntityRelevance(float visibleDistance, float leaveMargin, float interval);

public:
	bool IsLimited() const; // false if every distance is near
	bool IsNear(float distanceSquared, bool isShown) const;

	// each of count connections is due once per interval, spread evenly over the frames
	Due Advance(float deltaTime, std::size_t count);

private:
	float m_visibleDistance = 0.0f;
	float m_enterSquared = 0.0f;
	float m_leaveSquared = 0.0f;
	float m_interval = 0.0f;
	double m_due = 0.0; // connections, with the share of the next one
	std::size_t m_next = 0;
};
