#pragma once
#include "Navigation/NavigationCrowd.h"

#include <cstdint>
#include <optional>

// an entity which walks on the navigation mesh, moved by a NavigationSystem. Radius, height, speed and the like are those of
// NavigationAgentSettings
struct NavigationAgentComponent
{
	// saved data
	float radius = 0.4f;
	float height = 1.8f;
	float speed = 3.5f;
	float acceleration = 8.0f;
	float separation = 2.0f;
	float baseOffset = 0.0f; // height of the position of the entity above its feet
	float turnSpeed = 10.0f; // radians a second towards where it walks, 0 leaves the rotation alone
	// the system moves the transform. Without it the game moves the entity itself, such as with a character controller,
	// by desiredVelocity, and the system reads where it is
	bool movesTransform = true;
	std::uint32_t agentType = 0; // which system, and with that which mesh, moves it

	// set by the game
	std::optional<DirectX::XMFLOAT3> goal; // where to walk to, of the feet

	// runtime data, written by the system
	NavigationAgentState state = NavigationAgentState::Idle;
	DirectX::XMFLOAT3 desiredVelocity = { 0.0f, 0.0f, 0.0f };
};
