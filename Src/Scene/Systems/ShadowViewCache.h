#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/SceneLimits.h"
#include "LightSystem.h"

#include <span>

// what each shadow view sees, kept between frames, and when its map is outdated. No GPU, so it is covered by tests
class ShadowViewCache
{
public:
	// once per update, after the boxes are set. 'changed' are the scene indices with a new transform or box,
	// 'changedCasters' those of casters which moved, changed their pose, were added or removed.
	// The revision of a view rises if its frustum differs, or if it sees or saw one of those casters.
	// Slots without a view are forgotten
	void Update(std::span<ShadowView> views, std::span<const BoundingBox> bounds, std::span<const unsigned int> changed, std::span<const unsigned int> changedCasters);

	// by scene index, null if the camera slot has no shadow view
	const std::vector<std::uint8_t>* GetVisibility(unsigned int cameraIndex) const;

private:
	struct Slot
	{
		Frustum frustum = {};
		std::vector<std::uint8_t> visibility;
		std::uint64_t revision = 0;
		bool valid = false;
	};

private:
	std::array<Slot, SceneLimits::shadowCameraSlots> m_slots;
};
