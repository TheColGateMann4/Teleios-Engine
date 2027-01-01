#include "ClipPlayback.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

bool ClipPlayback::Play(const AnimationSet& animations, std::uint32_t clip, float fadeTime, bool loop, float speed, float animatorSpeed)
{
	if (!m_clips.empty() && m_clips.back().clip == clip && !HasFinished(animations, animatorSpeed))
	{
		m_clips.back().loop = loop;
		m_clips.back().speed = speed;
		return false;
	}

	PlayingClip playing;
	playing.clip = clip;
	playing.loop = loop;
	playing.speed = speed;
	playing.isStarting = true;

	if (speed * animatorSpeed < 0.0f)
		playing.time = animations.clips[clip].duration;

	if (m_clips.empty() || fadeTime <= 0.0f)
	{
		m_clips.clear();
		m_fadeTime = 0.0f;
	}
	else
	{
		// the current weights sum to 1, so the pose does not jump, also during another fade
		std::erase_if(m_clips, [](const PlayingClip& other) { return other.weight <= 0.0f; });

		if (m_clips.size() >= maxPlayingClips)
		{
			m_clips.erase(std::ranges::min_element(m_clips, {}, &PlayingClip::weight));

			float totalWeight = 0.0f;

			for (const PlayingClip& other : m_clips)
				totalWeight += other.weight;

			for (PlayingClip& other : m_clips)
				other.weight /= totalWeight;
		}

		for (PlayingClip& other : m_clips)
			other.fadeStartWeight = other.weight;

		playing.weight = 0.0f;
		m_fadeTime = fadeTime;
		m_fadeElapsed = 0.0f;
	}

	m_clips.push_back(playing);

	return true;
}

bool ClipPlayback::SetBlend(std::uint32_t first, std::uint32_t second, float weight, float firstSpeed, float secondSpeed)
{
	bool changed = false;

	const bool isBlending = m_clips.size() == 2 && m_clips[0].clip == first && m_clips[1].clip == second && m_fadeTime == 0.0f;

	if (!isBlending)
	{
		m_clips = { PlayingClip{ .clip = first, .isStarting = true }, PlayingClip{ .clip = second, .isStarting = true } };
		m_fadeTime = 0.0f;
		changed = true;
	}

	changed |= m_clips[1].weight != weight;

	m_clips[0].weight = 1.0f - weight;
	m_clips[0].speed = firstSpeed;
	m_clips[0].loop = true;
	m_clips[1].weight = weight;
	m_clips[1].speed = secondSpeed;
	m_clips[1].loop = true;

	return changed;
}

bool ClipPlayback::Stop()
{
	if (m_clips.empty())
		return false;

	m_clips.clear();
	m_fadeTime = 0.0f;

	return true;
}

bool ClipPlayback::SetTime(const AnimationSet& animations, float time)
{
	if (m_clips.empty())
		return false;

	m_clips.back().time = LimitTime(animations, m_clips.back(), time);
	m_clips.back().isStarting = false; // setting the time fires nothing

	return true;
}

bool ClipPlayback::Advance(const AnimationSet& animations, float deltaTime, float animatorSpeed, const EventSink* sink)
{
	bool changed = false;

	// what is needed for the events after the weights are known, only for clips which have any
	struct Step
	{
		std::size_t playing;
		float from;
		float unclamped;
		bool wasStarting;
	};

	std::array<Step, maxPlayingClips> steps;
	std::size_t stepCount = 0;

	for (std::size_t i = 0; i < m_clips.size(); i++)
	{
		PlayingClip& playing = m_clips[i];
		const float step = deltaTime * playing.speed * animatorSpeed;
		float time = LimitTime(animations, playing, playing.time + step);

		// a loop which ends exactly at its seam stays at the end, as one which reaches it in one turn does
		if (playing.loop && time == 0.0f && step > 0.0f)
			time = animations.clips[playing.clip].duration;

		if (step != 0.0f)
		{
			if (sink != nullptr && !animations.clips[playing.clip].events.empty())
				steps[stepCount++] = { i, playing.time, playing.time + step, playing.isStarting };

			playing.isStarting = false;
		}

		if (time != playing.time)
		{
			playing.time = time;
			changed = true;
		}
	}

	// fades run in real time, whatever the speed of the clips
	if (m_fadeTime > 0.0f)
	{
		m_fadeElapsed += std::abs(deltaTime);
		changed = true;

		const float progress = std::min(m_fadeElapsed / m_fadeTime, 1.0f);

		for (PlayingClip& playing : m_clips)
			playing.weight = playing.fadeStartWeight * (1.0f - progress);

		m_clips.back().weight = progress;
	}

	// clips are chosen by their weight after the step
	for (std::size_t i = 0; i < stepCount; i++)
	{
		const PlayingClip& playing = m_clips[steps[i].playing];
		const float weight = playing.weight * sink->weight;

		if (weight > 0.0f && weight >= sink->threshold)
			CollectEvents(animations.clips[playing.clip], playing, steps[i].from, steps[i].unclamped, steps[i].wasStarting, *sink->events);
	}

	// a finished fade leaves only the new clip
	if (m_fadeTime > 0.0f && m_fadeElapsed >= m_fadeTime)
	{
		m_clips.erase(m_clips.begin(), m_clips.end() - 1);
		m_fadeTime = 0.0f;
	}

	return changed;
}

void ClipPlayback::CollectEvents(const AnimationClip& clip, const PlayingClip& playing, float from, float unclamped,
	bool wasStarting, std::vector<PassedEvent>& events)
{
	const float duration = clip.duration;

	if (duration <= 0.0f)
		return;

	const float to = playing.time;
	const bool isForward = unclamped > from;

	// whole turns of the loop in the step. One which covers more of them than this fires only as many
	constexpr float maxLoops = 32.0f;
	const int loops = playing.loop ? static_cast<int>((std::min)(std::round(std::abs(unclamped - to) / duration), maxLoops)) : 0;

	// the time before is left out, unless the clip starts there, and the time after is taken. So the events at the seam of
	// a loop fire once, in the step which reaches them
	for (int loop = 0; loop <= loops; loop++)
	{
		const bool isFirst = loop == 0;
		const bool isLast = loop == loops;

		for (std::size_t i = 0; i < clip.events.size(); i++)
		{
			const AnimationEvent& event = clip.events[isForward ? i : clip.events.size() - 1 - i];
			const float time = event.time;

			const bool isPassed = !isFirst || (isForward ? time > from : time < from) || (wasStarting && time == from);
			const bool isReached = !isLast || (isForward ? time <= to : time >= to);

			if (isPassed && isReached)
				events.push_back({ playing.clip, &event });
		}
	}
}

const std::vector<ClipPlayback::PlayingClip>& ClipPlayback::GetClips() const
{
	return m_clips;
}

ClipPlayback::State ClipPlayback::GetState() const
{
	return { m_clips, m_fadeTime, m_fadeElapsed };
}

void ClipPlayback::SetState(State state)
{
	THROW_INTERNAL_ERROR_IF("Too many playing clips", state.clips.size() > maxPlayingClips);
	THROW_INTERNAL_ERROR_IF("A fade needs a playing clip", state.clips.empty() && state.fadeTime > 0.0f);

	m_clips = std::move(state.clips);
	m_fadeTime = state.fadeTime;
	m_fadeElapsed = state.fadeElapsed;
}

bool ClipPlayback::HasFinished(const AnimationSet& animations, float animatorSpeed) const
{
	if (m_clips.empty() || m_clips.back().loop)
		return false;

	const PlayingClip& playing = m_clips.back();

	if (playing.speed * animatorSpeed < 0.0f)
		return playing.time <= 0.0f;

	return playing.time >= animations.clips[playing.clip].duration;
}

void ClipPlayback::Sample(const AnimationSet& animations, AnimationPose& pose, AnimationPose& temporary, bool atStart) const
{
	const Skeleton& skeleton = animations.skeleton;

	float totalWeight = 0.0f;

	for (const PlayingClip& playing : m_clips)
	{
		if (playing.weight <= 0.0f)
			continue;

		const AnimationClip& clip = animations.clips[playing.clip];
		const float time = atStart ? 0.0f : playing.time;

		if (totalWeight == 0.0f)
		{
			pose.Sample(skeleton, clip, time);
			totalWeight = playing.weight;
		}
		else
		{
			temporary.Sample(skeleton, clip, time);
			totalWeight += playing.weight;
			pose.Blend(temporary, playing.weight / totalWeight);
		}
	}

	if (totalWeight == 0.0f)
		pose.SetBindPose(skeleton);
}

float ClipPlayback::LimitTime(const AnimationSet& animations, const PlayingClip& playing, float time)
{
	const float duration = animations.clips[playing.clip].duration;

	if (duration <= 0.0f)
		return 0.0f;

	if (!playing.loop)
		return std::clamp(time, 0.0f, duration);

	// the end itself is kept, it is where a negative speed starts
	if (time >= 0.0f && time <= duration)
		return time;

	const float wrapped = std::fmod(time, duration);

	return wrapped < 0.0f ? wrapped + duration : wrapped;
}
