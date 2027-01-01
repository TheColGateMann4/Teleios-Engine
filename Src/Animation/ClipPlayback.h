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
	bool Advance(const AnimationSet& animations, float deltaTime, float animatorSpeed);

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

private:
	std::vector<PlayingClip> m_clips;
	float m_fadeTime = 0.0f; // 0 without a fade
	float m_fadeElapsed = 0.0f;
};
