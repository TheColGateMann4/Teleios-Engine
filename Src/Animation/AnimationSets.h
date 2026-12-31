#pragma once
#include "AnimationSet.h"

#include <functional>
#include <memory>
#include <string>

// animation sets are shared by all models of a file and scale, while someone holds them. Main thread only
namespace AnimationSets
{
	// the set of the imported model at the path, from the shared asset library. Throws if the model has no skeleton
	std::shared_ptr<const AnimationSet> Load(const std::string& path, float scale);

	// the set of Load, made by create if nothing holds one for the path and scale
	std::shared_ptr<const AnimationSet> Share(const std::string& path, float scale, const std::function<AnimationSet()>& create);
}
