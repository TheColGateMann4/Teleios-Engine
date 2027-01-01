#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct AnimationClip;
struct AnimationSet;

// something which happens at a time of a clip, such as a footstep. Events belong to the clip. An animator fires those of
// clips with enough weight, see AnimatorComponent::GetFiredEvents
struct AnimationEvent
{
	float time = 0.0f; // in seconds, inside of the clip
	std::string name;
	float number = 0.0f;
	std::string text;
};

namespace AnimationEvents
{
	// keeps the events sorted by time, those of one time in the order they were added. The time is moved into the clip
	void Add(AnimationClip& clip, AnimationEvent event);

	// an event for a clip by its name, or "#index" for clips without one
	struct ClipEvent
	{
		std::string clip;
		AnimationEvent event;
	};

	// the text of a file of events: one event on each line with clip, time and name, separated by tabs, and optionally
	// "number=..." and "text=...". Empty lines and lines which start with '#' followed by a space are skipped.
	// Throws with the line number
	std::vector<ClipEvent> Parse(std::string_view text);

	// throws for a clip which the set does not have
	void Apply(AnimationSet& set, const std::vector<ClipEvent>& events);

	// appended to the path of a model file, for its events
	constexpr const char* fileSuffix = ".events";
}
