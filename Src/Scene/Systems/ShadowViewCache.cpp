#include "ShadowViewCache.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

void ShadowViewCache::Update(std::span<ShadowView> views, std::span<const BoundingBox> bounds, std::span<const unsigned int> changed, std::span<const unsigned int> changedCasters)
{
	std::array<bool, SceneLimits::shadowCameraSlots> used = {};

	for (ShadowView& view : views)
	{
		const size_t index = static_cast<size_t>(view.cameraIndex) - SceneLimits::maxCameras;

		THROW_INTERNAL_ERROR_IF("Shadow view had no shadow camera slot", index >= m_slots.size());

		Slot& slot = m_slots[index];
		used[index] = true;

		if (!slot.valid || slot.frustum != view.frustum)
		{
			slot.visibility.resize(bounds.size());
			slot.frustum = view.frustum;
			slot.valid = true;
			slot.revision++;

			for (size_t i = 0; i < bounds.size(); i++)
				slot.visibility[i] = slot.frustum.HasInside(bounds[i]);
		}
		else
		{
			// before the visibility is resized and overwritten, it still tells where the casters were.
			// Removed ones at the end have no box anymore, new ones no visibility yet
			const auto isAffected = [&](unsigned int i)
				{
					return (i < slot.visibility.size() && slot.visibility[i]) || (i < bounds.size() && slot.frustum.HasInside(bounds[i]));
				};

			if (std::ranges::any_of(changedCasters, isAffected))
				slot.revision++;

			slot.visibility.resize(bounds.size());

			for (const unsigned int i : changed)
				slot.visibility[i] = slot.frustum.HasInside(bounds[i]);
		}

		view.revision = slot.revision;
	}

	// nothing watches the casters for them, so they are outdated when they come back
	for (size_t i = 0; i < m_slots.size(); i++)
		if (!used[i])
			m_slots[i].valid = false;
}

const std::vector<std::uint8_t>* ShadowViewCache::GetVisibility(unsigned int cameraIndex) const
{
	const size_t index = static_cast<size_t>(cameraIndex) - SceneLimits::maxCameras;

	if (cameraIndex < SceneLimits::maxCameras || index >= m_slots.size() || !m_slots[index].valid)
		return nullptr;

	return &m_slots[index].visibility;
}
