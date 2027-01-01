#pragma once
#include "AnimationSet.h"
#include "AnimationEvents.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

// animation sets are shared by all models of a file and scale, while someone holds them. Main thread only
namespace AnimationSets
{
	// where a shared set came from
	struct Source
	{
		std::string path;
		float scale = 1.0f;
	};

	// the set of the imported model at the path, from the shared asset library. Throws if the model has no skeleton
	std::shared_ptr<const AnimationSet> Load(const std::string& path, float scale);

	// the set of Load, made by create if nothing holds one for the path and scale
	std::shared_ptr<const AnimationSet> Share(const std::string& path, float scale, const std::function<AnimationSet()>& create);

	// an event which code defines for a clip of an imported model. Every set of the path which is made afterwards has it,
	// so register events at startup, before the model is loaded. Throws if a set of the path is held already
	void AddEvent(const std::string& path, const std::string& clip, AnimationEvent event);

	// empty for a set which isn't shared, such as one made in code
	std::optional<Source> Find(const AnimationSet& set);
}
