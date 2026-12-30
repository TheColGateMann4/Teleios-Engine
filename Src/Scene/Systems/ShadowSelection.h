#pragma once
#include "Includes/CppIncludes.h"

// which lights get a shadow map, without anything which needs a GPU or the entities
namespace ShadowSelection
{
	constexpr std::uint64_t noLight = UINT64_MAX;

	// a held light is only replaced by one which is closer by this part of its distance
	constexpr float replaceMargin = 0.1f;

	// one light which casts shadows
	struct Candidate
	{
		std::uint64_t id = noLight; // smaller wins a tie
		int priority = 0; // higher first
		float distance = 0.0f; // to the camera, minus the range of the light
	};

	// 'slots' holds the ids of the lights which had a map before, noLight for free ones, and receives the new ones.
	// The size is the budget. A light which keeps a map keeps its slot
	void Select(std::span<const Candidate> candidates, std::span<std::uint64_t> slots);
}
