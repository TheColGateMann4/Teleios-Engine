#pragma once
#include "Animation/AnimationPose.h"
#include "Animation/AnimationSet.h"

#include <memory>

// plays clips of an animation set, on the root entity of a model. Updated by AnimationSystem
class AnimatorComponent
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

public:
	// starting clips during fades drops the one with the lowest weight from here on
	static constexpr size_t maxPlayingClips = 8;

public:
	AnimatorComponent() = default;
	explicit AnimatorComponent(std::shared_ptr<const AnimationSet> animations);

public: // control
	// cross-fades from whatever is playing over fadeTime seconds. Negative speed starts at the end.
	// Playing the newest clip again before it finished only changes loop and speed
	void Play(std::uint32_t clip, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);
	void Play(const std::string& clipName, float fadeTime = 0.0f, bool loop = true, float speed = 1.0f);

	// plays two looping clips mixed by weight, 0 is only the first one. For blends which change every frame, such as
	// walking and running by speed: clips which already play keep their times, and no fade runs
	void SetBlend(std::uint32_t first, std::uint32_t second, float weight, float firstSpeed = 1.0f, float secondSpeed = 1.0f);

	// back to the bind pose
	void Stop();

	void SetPaused(bool paused);
	void SetSpeed(float speed);
	void SetTime(float time); // of the newest clip, wrapped or clamped to it

public: // state
	const std::shared_ptr<const AnimationSet>& GetAnimations() const;
	const std::vector<PlayingClip>& GetPlayingClips() const; // oldest first
	float GetTime() const; // of the newest clip, 0 without one
	float GetSpeed() const;
	bool IsPaused() const;
	bool IsPlaying() const; // has a clip which is not paused and not at its end
	bool HasFinished() const; // the newest clip does not loop and is at its end

	// matrices from joint space to the space of the entity, empty before the first Update
	const std::vector<DirectX::XMMATRIX>& GetModelMatrices() const;

	// changes whenever the model matrices do, 0 before the first Update
	std::uint64_t GetPoseRevision() const;

public:
	// advances the clips and calculates the matrices, if anything changed
	void Update(float deltaTime);

private:
	// keeps the time inside of the clip
	float LimitTime(const PlayingClip& playing, float time) const;
	void Evaluate();

private:
	std::shared_ptr<const AnimationSet> m_animations;
	std::vector<PlayingClip> m_clips;
	float m_speed = 1.0f;
	bool m_paused = false;
	float m_fadeTime = 0.0f; // 0 without a fade
	float m_fadeElapsed = 0.0f;

	// runtime data
	bool m_outdated = true;
	std::uint64_t m_revision = 0;
	std::vector<DirectX::XMMATRIX> m_modelMatrices;
	AnimationPose m_pose;
	AnimationPose m_sample;
};
