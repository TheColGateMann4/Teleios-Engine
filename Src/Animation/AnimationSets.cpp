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

	// defined by code, by path
	std::map<std::string, std::vector<AnimationEvents::ClipEvent>>& GetEvents()
	{
		static std::map<std::string, std::vector<AnimationEvents::ClipEvent>> events;

		return events;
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

	AnimationSet made = create();

	if (const auto events = GetEvents().find(path); events != GetEvents().end())
		AnimationEvents::Apply(made, events->second);

	std::shared_ptr<const AnimationSet> set = std::make_shared<const AnimationSet>(std::move(made));
	cached = set;

	return set;
}

void AnimationSets::AddEvent(const std::string& path, const std::string& clip, AnimationEvent event)
{
	for (const auto& [key, cached] : GetCache())
		THROW_OBJECT_STATE_ERROR_IF(("Animation events have to be added before the model is loaded: " + path).c_str(), key.first == path && !cached.expired());

	GetEvents()[path].push_back({ clip, std::move(event) });
}

std::optional<AnimationSets::Source> AnimationSets::Find(const AnimationSet& set)
{
	for (const auto& [key, cached] : GetCache())
		if (cached.lock().get() == &set)
			return Source{ key.first, key.second };

	return std::nullopt;
}
