#pragma once
#include "Skeleton.h"
#include "AnimationClip.h"

// skeleton and clips of one file at one scale. Constant once loaded, shared by all animators
struct AnimationSet
{
	static constexpr std::uint32_t noClip = 0xFFFFFFFF;

	// first clip with the name, noClip if there is none
	std::uint32_t FindClip(const std::string& name) const
	{
		for (std::uint32_t i = 0; i < clips.size(); i++)
			if (clips[i].name == name)
				return i;

		return noClip;
	}

	Skeleton skeleton;
	std::vector<AnimationClip> clips;
	float scale = 1.0f; // uniform import scale, already applied
};
