#include "AnimationSets.h"

#include "Assets/ModelContent.h"
#include "Macros/ErrorMacros.h"

#include <map>

std::shared_ptr<const AnimationSet> AnimationSets::Load(const std::string& path, float scale)
{
	return Share(path, scale, [&path, scale]()
		{
			const ModelData model = ModelContent::Load(path);

			THROW_INTERNAL_ERROR_IF(("The model has no skeleton: " + path).c_str(), !model.animations);

			return ScaleAnimationSet(*model.animations, scale);
		});
}

std::shared_ptr<const AnimationSet> AnimationSets::Share(const std::string& path, float scale, const std::function<AnimationSet()>& create)
{
	static std::map<std::pair<std::string, float>, std::weak_ptr<const AnimationSet>> cache;

	std::weak_ptr<const AnimationSet>& cached = cache[{ path, scale }];

	if (std::shared_ptr<const AnimationSet> set = cached.lock())
		return set;

	std::shared_ptr<const AnimationSet> set = std::make_shared<const AnimationSet>(create());
	cached = set;

	return set;
}
