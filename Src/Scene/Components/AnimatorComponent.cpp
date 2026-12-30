#include "AnimatorComponent.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

AnimatorComponent::AnimatorComponent(std::shared_ptr<const AnimationSet> animations)
	:
	m_animations(std::move(animations))
{

}

void AnimatorComponent::Play(std::uint32_t clip, float fadeTime, bool loop, float speed)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);
	THROW_INTERNAL_ERROR_IF("Animation clip does not exist", clip >= m_animations->clips.size());
	THROW_INTERNAL_ERROR_IF("Fade time and speed have to be finite", !std::isfinite(fadeTime) || !std::isfinite(speed));

	if (!m_clips.empty() && m_clips.back().clip == clip && !HasFinished())
	{
		m_clips.back().loop = loop;
		m_clips.back().speed = speed;
		return;
	}

	PlayingClip playing;
	playing.clip = clip;
	playing.loop = loop;
	playing.speed = speed;

	if (speed * m_speed < 0.0f)
		playing.time = m_animations->clips[clip].duration;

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
	m_outdated = true;
}

void AnimatorComponent::Play(const std::string& clipName, float fadeTime, bool loop, float speed)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);

	const std::uint32_t clip = m_animations->FindClip(clipName);

	THROW_INTERNAL_ERROR_IF(("There is no animation clip \"" + clipName + "\"").c_str(), clip == AnimationSet::noClip);

	Play(clip, fadeTime, loop, speed);
}

void AnimatorComponent::SetBlend(std::uint32_t first, std::uint32_t second, float weight, float firstSpeed, float secondSpeed)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);
	THROW_INTERNAL_ERROR_IF("Animation clip does not exist", first >= m_animations->clips.size() || second >= m_animations->clips.size());
	THROW_INTERNAL_ERROR_IF("A clip can't be blended with itself", first == second);
	THROW_INTERNAL_ERROR_IF("Blend weight and speeds have to be finite", !std::isfinite(weight) || !std::isfinite(firstSpeed) || !std::isfinite(secondSpeed));

	weight = std::clamp(weight, 0.0f, 1.0f);

	const bool isBlending = m_clips.size() == 2 && m_clips[0].clip == first && m_clips[1].clip == second && m_fadeTime == 0.0f;

	if (!isBlending)
	{
		m_clips = { PlayingClip{ .clip = first }, PlayingClip{ .clip = second } };
		m_fadeTime = 0.0f;
		m_outdated = true;
	}

	m_outdated |= m_clips[1].weight != weight;

	m_clips[0].weight = 1.0f - weight;
	m_clips[0].speed = firstSpeed;
	m_clips[0].loop = true;
	m_clips[1].weight = weight;
	m_clips[1].speed = secondSpeed;
	m_clips[1].loop = true;
}

void AnimatorComponent::Stop()
{
	if (m_clips.empty())
		return;

	m_clips.clear();
	m_fadeTime = 0.0f;
	m_outdated = true;
}

void AnimatorComponent::SetPaused(bool paused)
{
	m_paused = paused;
}

void AnimatorComponent::SetSpeed(float speed)
{
	THROW_INTERNAL_ERROR_IF("Animation speed has to be finite", !std::isfinite(speed));

	m_speed = speed;
}

void AnimatorComponent::SetTime(float time)
{
	THROW_INTERNAL_ERROR_IF("Animation time has to be finite", !std::isfinite(time));

	if (m_clips.empty())
		return;

	m_clips.back().time = LimitTime(m_clips.back(), time);
	m_outdated = true;
}

const std::shared_ptr<const AnimationSet>& AnimatorComponent::GetAnimations() const
{
	return m_animations;
}

const std::vector<AnimatorComponent::PlayingClip>& AnimatorComponent::GetPlayingClips() const
{
	return m_clips;
}

float AnimatorComponent::GetTime() const
{
	return m_clips.empty() ? 0.0f : m_clips.back().time;
}

float AnimatorComponent::GetSpeed() const
{
	return m_speed;
}

bool AnimatorComponent::IsPaused() const
{
	return m_paused;
}

bool AnimatorComponent::IsPlaying() const
{
	return !m_clips.empty() && !m_paused && !HasFinished();
}

bool AnimatorComponent::HasFinished() const
{
	if (m_clips.empty() || m_clips.back().loop)
		return false;

	const PlayingClip& playing = m_clips.back();

	if (playing.speed * m_speed < 0.0f)
		return playing.time <= 0.0f;

	return playing.time >= m_animations->clips[playing.clip].duration;
}

const std::vector<DirectX::XMMATRIX>& AnimatorComponent::GetModelMatrices() const
{
	return m_modelMatrices;
}

std::uint64_t AnimatorComponent::GetPoseRevision() const
{
	return m_revision;
}

void AnimatorComponent::Update(float deltaTime)
{
	if (m_animations == nullptr)
		return;

	if (!m_paused && std::isfinite(deltaTime) && deltaTime != 0.0f)
	{
		for (PlayingClip& playing : m_clips)
		{
			const float time = LimitTime(playing, playing.time + deltaTime * playing.speed * m_speed);

			if (time != playing.time)
			{
				playing.time = time;
				m_outdated = true;
			}
		}

		// fades run in real time, whatever the speed of the clips
		if (m_fadeTime > 0.0f)
		{
			m_fadeElapsed += std::abs(deltaTime);
			m_outdated = true;

			const float progress = std::min(m_fadeElapsed / m_fadeTime, 1.0f);

			for (PlayingClip& playing : m_clips)
				playing.weight = playing.fadeStartWeight * (1.0f - progress);

			m_clips.back().weight = progress;

			if (progress >= 1.0f)
			{
				m_clips.erase(m_clips.begin(), m_clips.end() - 1);
				m_fadeTime = 0.0f;
			}
		}
	}

	if (m_outdated)
		Evaluate();
}

float AnimatorComponent::LimitTime(const PlayingClip& playing, float time) const
{
	const float duration = m_animations->clips[playing.clip].duration;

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

void AnimatorComponent::Evaluate()
{
	const Skeleton& skeleton = m_animations->skeleton;

	float totalWeight = 0.0f;

	for (const PlayingClip& playing : m_clips)
	{
		if (playing.weight <= 0.0f)
			continue;

		const AnimationClip& clip = m_animations->clips[playing.clip];

		if (totalWeight == 0.0f)
		{
			m_pose.Sample(skeleton, clip, playing.time);
			totalWeight = playing.weight;
		}
		else
		{
			m_sample.Sample(skeleton, clip, playing.time);
			totalWeight += playing.weight;
			m_pose.Blend(m_sample, playing.weight / totalWeight);
		}
	}

	if (totalWeight == 0.0f)
		m_pose.SetBindPose(skeleton);

	m_pose.CalculateModelMatrices(skeleton, m_modelMatrices);

	m_outdated = false;
	m_revision++;
}
