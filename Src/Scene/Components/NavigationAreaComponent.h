#pragma once
#include "Navigation/NavigationTypes.h"

// another kind of ground for navigation, such as a road, water or a forbidden place
struct NavigationAreaComponent
{
	// saved data
	std::uint32_t area = NavigationAreas::forbidden; // see NavigationAreas
	// a box around the entity, turned with it around Y. Without it the surface of the body of the entity has the area,
	// which can't keep anyone out: for forbidden places use a box
	bool isBox = true;
	DirectX::XMFLOAT3 halfExtents = { 1.0f, 1.0f, 1.0f };
};
