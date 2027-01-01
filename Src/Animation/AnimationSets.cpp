#include "AnimationSets.h"

#include "Assets/ModelContent.h"
#include "Macros/ErrorMacros.h"

#include <map>

namespace
{
	using Cache = std::map<std::pair<std::string, float>, std::weak_ptr<const AnimationSet>>;

	Cache& GetCache()
	{
		static Cache cache;

		return cache;
	}
}

std::shared_ptr<const AnimationSet> AnimationSets::Load(const std::string& path, float scale)
{
	return Share(path, scale, [&path, scale]()
		{
			const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(path);

			THROW_INTERNAL_ERROR_IF(("The model has no skeleton: " + path).c_str(), !model->animations);

			return ScaleAnimationSet(*model->animations, scale);
		});
}

std::shared_ptr<const AnimationSet> AnimationSets::Share(const std::string& path, float scale, const std::function<AnimationSet()>& create)
{
	std::weak_ptr<const AnimationSet>& cached = GetCache()[{ path, scale }];

	if (std::shared_ptr<const AnimationSet> set = cached.lock())
		return set;

	std::shared_ptr<const AnimationSet> set = std::make_shared<const AnimationSet>(create());
	cached = set;

	return set;
}

std::optional<AnimationSets::Source> AnimationSets::Find(const AnimationSet& set)
{
	for (const auto& [key, cached] : GetCache())
		if (cached.lock().get() == &set)
			return Source{ key.first, key.second };

	return std::nullopt;
}
