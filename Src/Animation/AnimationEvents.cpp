#include "AnimationEvents.h"
#include "AnimationSet.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <charconv>

namespace
{
	[[noreturn]] void Fail(size_t line, const std::string& reason)
	{
		THROW_INTERNAL_ERROR(("Animation events, line " + std::to_string(line) + ": " + reason).c_str());
	}

	float ReadNumber(std::string_view text, size_t line)
	{
		float value = 0.0f;
		const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);

		if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value))
			Fail(line, "\"" + std::string(text) + "\" is not a number");

		return value;
	}

	std::uint32_t FindClip(const AnimationSet& set, const std::string& name)
	{
		const std::uint32_t clip = set.FindClip(name);

		if (clip != AnimationSet::noClip || !name.starts_with('#'))
			return clip;

		std::uint32_t index = 0;
		const auto [end, error] = std::from_chars(name.data() + 1, name.data() + name.size(), index);

		return error == std::errc() && end == name.data() + name.size() && index < set.clips.size() ? index : AnimationSet::noClip;
	}
}

void AnimationEvents::Add(AnimationClip& clip, AnimationEvent event)
{
	THROW_INTERNAL_ERROR_IF("Time of an animation event has to be finite", !std::isfinite(event.time));

	event.time = std::clamp(event.time, 0.0f, (std::max)(clip.duration, 0.0f));

	const auto place = std::ranges::upper_bound(clip.events, event.time, {}, &AnimationEvent::time);
	clip.events.insert(place, std::move(event));
}

std::vector<AnimationEvents::ClipEvent> AnimationEvents::Parse(std::string_view text)
{
	std::vector<ClipEvent> result;

	// a byte order mark, which editors write
	if (text.starts_with("\xEF\xBB\xBF"))
		text.remove_prefix(3);

	size_t lineNumber = 0;

	while (!text.empty())
	{
		lineNumber++;

		const size_t end = text.find('\n');
		std::string_view line = text.substr(0, end);
		text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);

		if (line.ends_with('\r'))
			line.remove_suffix(1);

		if (line.empty() || line == "#" || line.starts_with("# "))
			continue;

		std::vector<std::string_view> columns;

		for (size_t begin = 0; begin <= line.size();)
		{
			const size_t tab = (std::min)(line.find('\t', begin), line.size());
			columns.push_back(line.substr(begin, tab - begin));
			begin = tab + 1;
		}

		if (columns.size() < 3 || columns[0].empty() || columns[2].empty())
			Fail(lineNumber, "clip, time and name are needed, separated by tabs");

		ClipEvent& entry = result.emplace_back();
		entry.clip = columns[0];
		entry.event.time = ReadNumber(columns[1], lineNumber);
		entry.event.name = columns[2];

		for (size_t i = 3; i < columns.size(); i++)
		{
			if (columns[i].starts_with("number="))
				entry.event.number = ReadNumber(columns[i].substr(7), lineNumber);
			else if (columns[i].starts_with("text="))
				entry.event.text = columns[i].substr(5);
			else if (!columns[i].empty())
				Fail(lineNumber, "unknown column \"" + std::string(columns[i]) + "\"");
		}
	}

	return result;
}

void AnimationEvents::Apply(AnimationSet& set, const std::vector<ClipEvent>& events)
{
	for (const ClipEvent& entry : events)
	{
		const std::uint32_t clip = FindClip(set, entry.clip);

		THROW_INTERNAL_ERROR_IF(("Animation events: there is no clip \"" + entry.clip + "\"").c_str(), clip == AnimationSet::noClip);

		Add(set.clips[clip], entry.event);
	}
}
