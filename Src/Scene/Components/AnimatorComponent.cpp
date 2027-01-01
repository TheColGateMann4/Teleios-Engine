#include "AnimatorComponent.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

AnimatorComponent::AnimatorComponent(std::shared_ptr<const AnimationSet> animations)
	:
	m_animations(std::move(animations))
{

}

bool AnimatorComponent::Ramp::Set(float newTarget, float fadeTime)
{
	// asking again for the running fade does not restart it
	if (newTarget == target && (fadeTime > 0.0f || value == target))
		return false;

	start = value;
	target = newTarget;
	time = fadeTime;
	elapsed = 0.0f;

	if (fadeTime > 0.0f)
		return false;

	const bool changed = value != target;
	value = target;

	return changed;
}

bool AnimatorComponent::Ramp::Advance(float deltaTime)
{
	if (value == target)
		return false;

	elapsed += std::abs(deltaTime);

	const float progress = std::min(elapsed / time, 1.0f);
	const float previous = value;
	value = progress >= 1.0f ? target : start + (target - start) * progress;

	return value != previous;
}

float AnimatorComponent::Layer::GetWeight() const
{
	return playback.GetClips().empty() ? 0.0f : weight.value * presence.value;
}

void AnimatorComponent::Play(std::uint32_t clip, float fadeTime, bool loop, float speed)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);
	THROW_INTERNAL_ERROR_IF("Animation clip does not exist", clip >= m_animations->clips.size());
	THROW_INTERNAL_ERROR_IF("Fade time and speed have to be finite", !std::isfinite(fadeTime) || !std::isfinite(speed));

	m_outdated |= m_base.Play(*m_animations, clip, fadeTime, loop, speed, m_speed);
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

	m_outdated |= m_base.SetBlend(first, second, std::clamp(weight, 0.0f, 1.0f), firstSpeed, secondSpeed);
}

void AnimatorComponent::Stop()
{
	m_outdated |= m_base.Stop();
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

	// without clips there is nothing to read from the animations
	if (!m_base.GetClips().empty())
		m_outdated |= m_base.SetTime(*m_animations, time);
}

std::size_t AnimatorComponent::AddLayer(std::string name, BoneMask mask, AnimationLayerMode mode, AdditiveReference reference)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);
	THROW_INTERNAL_ERROR_IF("Bone mask does not fit the skeleton",
		!mask.IsEmpty() && mask.GetWeights().size() != m_animations->skeleton.GetJointCount());

	Layer& layer = m_layers.emplace_back();
	layer.name = std::move(name);
	layer.mask = std::move(mask);
	layer.mode = mode;
	layer.reference = reference;

	return m_layers.size() - 1;
}

void AnimatorComponent::PlayOnLayer(std::size_t layer, std::uint32_t clip, float fadeTime, bool loop, float speed)
{
	Layer& target = GetLayer(layer);

	THROW_INTERNAL_ERROR_IF("Animation clip does not exist", clip >= m_animations->clips.size());
	THROW_INTERNAL_ERROR_IF("Fade time and speed have to be finite", !std::isfinite(fadeTime) || !std::isfinite(speed));

	bool changed = false;

	// nothing to cross-fade from, so the whole layer fades in
	if (target.playback.GetClips().empty())
		target.presence = fadeTime > 0.0f ? Ramp{ 0.0f, 0.0f, 0.0f } : Ramp{};

	changed |= target.presence.Set(1.0f, fadeTime);
	changed |= target.playback.Play(*m_animations, clip, fadeTime, loop, speed, m_speed);

	m_outdated |= changed && target.GetWeight() > 0.0f;
}

void AnimatorComponent::PlayOnLayer(std::size_t layer, const std::string& clipName, float fadeTime, bool loop, float speed)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);

	const std::uint32_t clip = m_animations->FindClip(clipName);

	THROW_INTERNAL_ERROR_IF(("There is no animation clip \"" + clipName + "\"").c_str(), clip == AnimationSet::noClip);

	PlayOnLayer(layer, clip, fadeTime, loop, speed);
}

void AnimatorComponent::StopLayer(std::size_t layer, float fadeTime)
{
	Layer& target = GetLayer(layer);

	THROW_INTERNAL_ERROR_IF("Fade time has to be finite", !std::isfinite(fadeTime));

	const bool wasVisible = target.GetWeight() > 0.0f;

	target.presence.Set(0.0f, fadeTime);

	if (target.presence.value == 0.0f && target.presence.target == 0.0f)
		m_outdated |= target.playback.Stop() && wasVisible;
}

void AnimatorComponent::SetLayerWeight(std::size_t layer, float weight, float fadeTime)
{
	Layer& target = GetLayer(layer);

	THROW_INTERNAL_ERROR_IF("Layer weight and fade time have to be finite", !std::isfinite(weight) || !std::isfinite(fadeTime));

	const bool changed = target.weight.Set(std::clamp(weight, 0.0f, 1.0f), fadeTime);

	m_outdated |= changed && !target.playback.GetClips().empty();
}

void AnimatorComponent::SetLayerMask(std::size_t layer, BoneMask mask)
{
	Layer& target = GetLayer(layer);

	THROW_INTERNAL_ERROR_IF("Bone mask does not fit the skeleton",
		!mask.IsEmpty() && mask.GetWeights().size() != m_animations->skeleton.GetJointCount());

	if (target.mask == mask)
		return;

	target.mask = std::move(mask);
	m_outdated |= target.GetWeight() > 0.0f;
}

void AnimatorComponent::SetJointOverride(std::uint32_t joint, const DirectX::XMFLOAT4& rotation, float weight, JointOverrideSpace space)
{
	const DirectX::XMVECTOR value = DirectX::XMLoadFloat4(&rotation);
	const float length = DirectX::XMVectorGetX(DirectX::XMVector4LengthSq(value));

	THROW_INTERNAL_ERROR_IF("Rotation of a joint override has to be a finite quaternion", !std::isfinite(length) || length <= 0.0f);

	JointOverride change;
	change.joint = joint;
	change.space = space;
	change.weight = weight;
	DirectX::XMStoreFloat4(&change.rotation, DirectX::XMQuaternionNormalize(value));

	SetOverride(change);
}

void AnimatorComponent::AimJoint(std::uint32_t joint, const DirectX::XMFLOAT3& axis, const DirectX::XMFLOAT3& direction, float maxAngle, float weight)
{
	JointOverride change;
	change.joint = joint;
	change.type = JointOverrideType::AimDirection;
	change.axis = axis;
	change.aim = direction;
	change.maxAngle = maxAngle;
	change.weight = weight;

	SetOverride(change);
}

void AnimatorComponent::AimJointAt(std::uint32_t joint, const DirectX::XMFLOAT3& axis, const DirectX::XMFLOAT3& target, float maxAngle, float weight)
{
	JointOverride change;
	change.joint = joint;
	change.type = JointOverrideType::AimTarget;
	change.axis = axis;
	change.aim = target;
	change.maxAngle = maxAngle;
	change.weight = weight;

	SetOverride(change);
}

void AnimatorComponent::ClearJointOverride(std::uint32_t joint)
{
	const auto found = std::ranges::find(m_overrides, joint, &JointOverride::joint);

	if (found == m_overrides.end())
		return;

	m_outdated |= found->weight > 0.0f;
	m_overrides.erase(found);
}

void AnimatorComponent::ClearJointOverrides()
{
	for (const JointOverride& change : m_overrides)
		m_outdated |= change.weight > 0.0f;

	m_overrides.clear();
}

void AnimatorComponent::SetPose(std::span<const JointTransform> joints, float weight, const BoneMask& mask)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);

	const std::size_t jointCount = m_animations->skeleton.GetJointCount();

	THROW_INTERNAL_ERROR_IF("A pose needs one transform for each joint", joints.size() != jointCount);
	THROW_INTERNAL_ERROR_IF("Bone mask does not fit the skeleton", !mask.IsEmpty() && mask.GetWeights().size() != jointCount);
	THROW_INTERNAL_ERROR_IF("Weight of a pose has to be finite", !std::isfinite(weight));

	const bool isSame = m_external.joints.size() == jointCount && m_externalMask == mask &&
		std::memcmp(m_external.joints.data(), joints.data(), joints.size_bytes()) == 0;

	if (!isSame)
	{
		m_external.joints.assign(joints.begin(), joints.end());
		m_externalMask = mask;
		m_outdated |= m_externalWeight > 0.0f;
	}

	SetPoseWeight(weight);
}

void AnimatorComponent::SetPoseWeight(float weight)
{
	THROW_INTERNAL_ERROR_IF("Weight of a pose has to be finite", !std::isfinite(weight));
	THROW_OBJECT_STATE_ERROR_IF("Animator has no pose from code", m_external.joints.empty());

	const float limited = std::clamp(weight, 0.0f, 1.0f);

	m_outdated |= limited != m_externalWeight;
	m_externalWeight = limited;
}

void AnimatorComponent::ClearPose()
{
	m_outdated |= m_externalWeight > 0.0f;
	m_external.joints.clear();
	m_externalMask = {};
	m_externalWeight = 0.0f;
}

bool AnimatorComponent::HasPose() const
{
	return !m_external.joints.empty();
}

float AnimatorComponent::GetPoseWeight() const
{
	return m_externalWeight;
}

void AnimatorComponent::SetEventWeightThreshold(float threshold)
{
	THROW_INTERNAL_ERROR_IF("Weight threshold of events has to be finite", !std::isfinite(threshold));

	m_eventThreshold = threshold;
}

const std::vector<AnimatorComponent::FiredEvent>& AnimatorComponent::GetFiredEvents() const
{
	return m_firedEvents;
}

const AnimationPose& AnimatorComponent::GetPose() const
{
	return m_pose;
}

const std::shared_ptr<const AnimationSet>& AnimatorComponent::GetAnimations() const
{
	return m_animations;
}

const std::vector<AnimatorComponent::PlayingClip>& AnimatorComponent::GetPlayingClips() const
{
	return m_base.GetClips();
}

const std::vector<AnimatorComponent::Layer>& AnimatorComponent::GetLayers() const
{
	return m_layers;
}

const std::vector<JointOverride>& AnimatorComponent::GetJointOverrides() const
{
	return m_overrides;
}

float AnimatorComponent::GetTime() const
{
	return m_base.GetClips().empty() ? 0.0f : m_base.GetClips().back().time;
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
	return !m_base.GetClips().empty() && !m_paused && !HasFinished();
}

bool AnimatorComponent::HasFinished() const
{
	return !m_base.GetClips().empty() && m_base.HasFinished(*m_animations, m_speed);
}

const std::vector<DirectX::XMMATRIX>& AnimatorComponent::GetModelMatrices() const
{
	return m_modelMatrices;
}

std::uint64_t AnimatorComponent::GetPoseRevision() const
{
	return m_revision;
}

AnimatorComponent::State AnimatorComponent::GetState() const
{
	State state;
	state.base = m_base.GetState();
	state.overrides = m_overrides;
	state.speed = m_speed;
	state.paused = m_paused;

	for (const Layer& layer : m_layers)
		state.layers.push_back({ layer.name, layer.mask, layer.mode, layer.reference, layer.playback.GetState(), layer.weight, layer.presence });

	return state;
}

void AnimatorComponent::SetState(State state)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);

	const std::size_t jointCount = m_animations->skeleton.GetJointCount();

	// all checked before anything changes
	const auto checkPlayback = [&](const ClipPlayback::State& playback)
		{
			for (const PlayingClip& playing : playback.clips)
			{
				THROW_INTERNAL_ERROR_IF("Animation clip does not exist", playing.clip >= m_animations->clips.size());
			}
		};

	checkPlayback(state.base);

	for (const LayerState& layer : state.layers)
	{
		checkPlayback(layer.playback);
		THROW_INTERNAL_ERROR_IF("Bone mask does not fit the skeleton", !layer.mask.IsEmpty() && layer.mask.GetWeights().size() != jointCount);
	}

	std::ranges::sort(state.overrides, {}, &JointOverride::joint);

	for (std::size_t i = 0; i < state.overrides.size(); i++)
	{
		THROW_INTERNAL_ERROR_IF("Joint does not exist", state.overrides[i].joint >= jointCount);
		THROW_INTERNAL_ERROR_IF("A joint has two overrides", i > 0 && state.overrides[i].joint == state.overrides[i - 1].joint);
	}

	ClipPlayback base;
	base.SetState(std::move(state.base));

	std::vector<Layer> layers;

	for (LayerState& saved : state.layers)
	{
		Layer& layer = layers.emplace_back();
		layer.name = std::move(saved.name);
		layer.mask = std::move(saved.mask);
		layer.mode = saved.mode;
		layer.reference = saved.reference;
		layer.playback.SetState(std::move(saved.playback));
		layer.weight = saved.weight;
		layer.presence = saved.presence;
	}

	m_base = std::move(base);
	m_layers = std::move(layers);
	m_overrides = std::move(state.overrides);
	m_speed = state.speed;
	m_paused = state.paused;
	m_outdated = true;
}

void AnimatorComponent::Update(float deltaTime)
{
	m_firedEvents.clear();

	if (m_animations == nullptr)
		return;

	if (!m_paused && std::isfinite(deltaTime) && deltaTime != 0.0f)
	{
		// a pose from code over all joints takes that much of the weight of the clips
		const ClipPlayback::EventSink sink{ &m_passedEvents, m_externalMask.IsEmpty() ? 1.0f - m_externalWeight : 1.0f, m_eventThreshold };

		const bool changed = m_base.Advance(*m_animations, deltaTime, m_speed, &sink);
		m_outdated |= changed && !IsPoseCovered();

		AddFiredEvents(0);

		if (!m_layers.empty())
			AdvanceLayers(deltaTime);
	}

	if (m_outdated)
		Evaluate();
}

void AnimatorComponent::Refresh()
{
	if (m_animations != nullptr && m_outdated)
		Evaluate();
}

AnimatorComponent::Layer& AnimatorComponent::GetLayer(std::size_t layer)
{
	THROW_INTERNAL_ERROR_IF("Animation layer does not exist", layer >= m_layers.size());

	return m_layers[layer];
}

void AnimatorComponent::SetOverride(const JointOverride& change)
{
	THROW_OBJECT_STATE_ERROR_IF("Animator has no animations", m_animations == nullptr);
	THROW_INTERNAL_ERROR_IF("Joint does not exist", change.joint >= m_animations->skeleton.GetJointCount());
	THROW_INTERNAL_ERROR_IF("Weight and largest angle of a joint override have to be finite",
		!std::isfinite(change.weight) || !std::isfinite(change.maxAngle));
	THROW_INTERNAL_ERROR_IF("Axis and aim of a joint override have to be finite",
		!std::isfinite(change.axis.x + change.axis.y + change.axis.z) || !std::isfinite(change.aim.x + change.aim.y + change.aim.z));

	JointOverride value = change;
	value.weight = std::clamp(value.weight, 0.0f, 1.0f);
	value.maxAngle = std::max(value.maxAngle, 0.0f);

	const auto found = std::ranges::lower_bound(m_overrides, value.joint, {}, &JointOverride::joint);

	if (found == m_overrides.end() || found->joint != value.joint)
	{
		m_outdated |= value.weight > 0.0f;
		m_overrides.insert(found, value);
	}
	else if (!found->IsSame(value))
	{
		m_outdated |= value.weight > 0.0f || found->weight > 0.0f;
		*found = value;
	}
}

void AnimatorComponent::AddFiredEvents(std::uint32_t layer)
{
	for (const ClipPlayback::PassedEvent& passed : m_passedEvents)
		m_firedEvents.push_back({ layer, passed.clip, passed.event });

	m_passedEvents.clear();
}

bool AnimatorComponent::IsPoseCovered() const
{
	return m_externalWeight >= 1.0f && m_externalMask.IsEmpty();
}

void AnimatorComponent::AdvanceLayers(float deltaTime)
{
	const float visible = m_externalMask.IsEmpty() ? 1.0f - m_externalWeight : 1.0f;

	for (std::size_t i = 0; i < m_layers.size(); i++)
	{
		Layer& layer = m_layers[i];
		const float before = layer.GetWeight();

		// fades run in real time, like those of the clips
		bool changed = layer.weight.Advance(deltaTime);
		changed |= layer.presence.Advance(deltaTime);
		const ClipPlayback::EventSink sink{ &m_passedEvents, layer.GetWeight() * visible, m_eventThreshold };
		changed |= layer.playback.Advance(*m_animations, deltaTime, m_speed, &sink);
		AddFiredEvents(static_cast<std::uint32_t>(i + 1));

		const bool wasVisible = before > 0.0f;

		if (layer.presence.value == 0.0f && layer.presence.target == 0.0f)
			layer.playback.Stop();

		// a layer which can't be seen may advance without changing the pose
		m_outdated |= changed && (wasVisible || layer.GetWeight() > 0.0f) && !IsPoseCovered();
	}
}

void AnimatorComponent::ApplyLayers()
{
	for (const Layer& layer : m_layers)
	{
		const float weight = layer.GetWeight();

		if (weight <= 0.0f)
			continue;

		layer.playback.Sample(*m_animations, m_layerPose, m_sample);

		if (layer.mode == AnimationLayerMode::Override)
		{
			m_pose.BlendMasked(m_layerPose, weight, layer.mask.GetWeights());
			continue;
		}

		if (layer.reference == AdditiveReference::FirstFrame)
			layer.playback.Sample(*m_animations, m_referencePose, m_sample, true);
		else
			m_referencePose.SetBindPose(m_animations->skeleton);

		m_pose.AddDifference(m_layerPose, m_referencePose, weight, layer.mask.GetWeights());
	}
}

void AnimatorComponent::Evaluate()
{
	const Skeleton& skeleton = m_animations->skeleton;

	m_outdated = false;
	m_revision++;

	if (IsPoseCovered())
	{
		m_pose.joints = m_external.joints;
		m_pose.CalculateModelMatrices(skeleton, m_modelMatrices);
		return;
	}

	m_base.Sample(*m_animations, m_pose, m_sample);

	if (!m_layers.empty())
		ApplyLayers();

	m_pose.CalculateModelMatrices(skeleton, m_modelMatrices);

	if (!m_overrides.empty())
		JointOverrides::Apply(skeleton, m_overrides, m_pose, m_modelMatrices);

	if (m_externalWeight > 0.0f)
	{
		m_pose.BlendMasked(m_external, m_externalWeight, m_externalMask.GetWeights());
		m_pose.CalculateModelMatrices(skeleton, m_modelMatrices);
	}
}
