#pragma once
#include "AnimationPose.h"
#include "AnimationSet.h"

// playing and fading clips of the base layer and of each further layer of an animator. Arguments are checked by the animator.
// Methods return true when the pose of the clips changed
class ClipPlayback
{
public:
	struct PlayingClip
	{
		std::uint32_t clip = 0;
		float time = 0.0f; // in seconds
		float speed = 1.0f; // multiplied by the speed of the animator
		bool loop = true;
		float weight = 1.0f; // weights of all playing clips sum to 1
		float fadeStartWeight = 0.0f; // weight when the running fade started
		bool isStarting = false; // hasn't moved since it started, so the events at its first time are still to come
	};

	// an event which a playing clip passed
	struct PassedEvent
	{
		std::uint32_t clip = 0;
		const AnimationEvent* event = nullptr;
	};

	// where Advance puts the events which clips passed
	struct EventSink
	{
		std::vector<PassedEvent>* events = nullptr;
		float weight = 1.0f; // of the whole playback
		float threshold = 0.5f; // clips whose weight times that of the playback is below it fire nothing
	};

	// everything which decides how it goes on, as plain data
	struct State
	{
		std::vector<PlayingClip> clips; // oldest first
		float fadeTime = 0.0f; // 0 without a fade
		float fadeElapsed = 0.0f;
	};

public:
	// starting clips during fades drops the one with the lowest weight from here on
	static constexpr size_t maxPlayingClips = 8;

public:
	bool Play(const AnimationSet& animations, std::uint32_t clip, float fadeTime, bool loop, float speed, float animatorSpeed);
	bool SetBlend(std::uint32_t first, std::uint32_t second, float weight, float firstSpeed, float secondSpeed);
	bool Stop();
	bool SetTime(const AnimationSet& animations, float time);
	// events are appended in the order of the clips and, for each, in the order they are passed
	bool Advance(const AnimationSet& animations, float deltaTime, float animatorSpeed, const EventSink* sink = nullptr);

public:
	const std::vector<PlayingClip>& GetClips() const; // oldest first
	State GetState() const;
	// throws for more than maxPlayingClips or a fade without clips. The indices of the clips are not checked
	void SetState(State state);
	bool HasFinished(const AnimationSet& animations, float animatorSpeed) const;

	// blend of the clips, the bind pose without any. atStart samples all of them at their first frame.
	// temporary is only used with more than one clip
	void Sample(const AnimationSet& animations, AnimationPose& pose, AnimationPose& temporary, bool atStart = false) const;

private:
	// keeps the time inside of the clip
	static float LimitTime(const AnimationSet& animations, const PlayingClip& playing, float time);

	// the events between from and the time of the clip now, unclamped is where the step would lead without wrapping
	static void CollectEvents(const AnimationClip& clip, const PlayingClip& playing, float from, float unclamped,
		bool wasStarting, std::vector<PassedEvent>& events);

private:
	std::vector<PlayingClip> m_clips;
	float m_fadeTime = 0.0f; // 0 without a fade
	float m_fadeElapsed = 0.0f;
};
