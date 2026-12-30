#include "SteamAudioReverbVolume.h"
#include "Audio/SteamAudio/SteamAudioConversions.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>

namespace
{
	DirectX::XMFLOAT3 CheckHalfExtents(const DirectX::XMFLOAT3& halfExtents)
	{
		THROW_INTERNAL_ERROR_IF("Reverb volume half extents have to be positive and finite",
			!(halfExtents.x > 0.0f) || !std::isfinite(halfExtents.x) ||
			!(halfExtents.y > 0.0f) || !std::isfinite(halfExtents.y) ||
			!(halfExtents.z > 0.0f) || !std::isfinite(halfExtents.z));

		return halfExtents;
	}

	float CheckDecayTime(float decayTime)
	{
		THROW_INTERNAL_ERROR_IF("Reverb volume decay time has to be positive and finite", !(decayTime > 0.0f) || !std::isfinite(decayTime));

		return decayTime;
	}

	float CheckUnitRange(float value, const char* message)
	{
		THROW_INTERNAL_ERROR_IF(message, !(value >= 0.0f && value <= 1.0f));

		return value;
	}

	float CheckFadeDistance(float fadeDistance)
	{
		THROW_INTERNAL_ERROR_IF("Reverb volume fade distance has to be zero or positive", !(fadeDistance >= 0.0f) || !std::isfinite(fadeDistance));

		return fadeDistance;
	}
}

SteamAudioReverbNode::SteamAudioReverbNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate)
	:
	m_clock(clock),
	m_core(sampleRate)
{
	Initialize(graph, true);
}

SteamAudioReverbNode::~SteamAudioReverbNode()
{
	Disconnect();
	m_clock.Wait();
}

void SteamAudioReverbNode::SetParameters(float decayTime, float damping, float gain) noexcept
{
	m_targetDecayTime.store(decayTime, std::memory_order_relaxed);
	m_targetDamping.store(damping, std::memory_order_relaxed);
	m_targetGain.store(gain, std::memory_order_relaxed);
}

void SteamAudioReverbNode::Process(const float* input, float* output, unsigned int frameCount) noexcept
{
	if (frameCount == 0)
		return;

	const float decayTime = m_targetDecayTime.load(std::memory_order_relaxed);
	const float damping = m_targetDamping.load(std::memory_order_relaxed);
	const float targetGain = m_targetGain.load(std::memory_order_relaxed);

	float maxAbs = 0.0f;

	if (input != nullptr)
	{
		for (unsigned int i = 0; i < frameCount * 2; i++)
		{
			const float value = std::fabs(input[i]);

			if (value > maxAbs)
				maxAbs = value;
		}
	}

	const bool isSilent = maxAbs < 1e-7f;
	const bool isGainZero = targetGain <= 0.0f && m_gain <= 0.0f;

	if ((isSilent && m_tailFrames == 0) || isGainZero)
	{
		std::fill(output, output + static_cast<size_t>(frameCount) * 2, 0.0f);

		if (m_isActive)
		{
			m_core.Reset();
			m_isActive = false;
		}

		m_tailFrames = 0;
		m_gain = 0.0f;
		return;
	}

	if (!isSilent)
		m_tailFrames = m_core.GetTailFrames(decayTime);
	else
		m_tailFrames -= std::min(m_tailFrames, frameCount);

	m_isActive = true;

	const float gainStep = (targetGain - m_gain) / static_cast<float>(frameCount);
	const float smoothing = 1.0f - 0.9f * std::clamp(damping, 0.0f, 1.0f);

	float gains[SteamAudioReverbCore::lineCount];
	m_core.ComputeGains(std::max(decayTime, 0.001f), gains);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		const float gain = m_gain + gainStep * static_cast<float>(frame + 1);
		const float left = input != nullptr ? input[frame * 2] : 0.0f;
		const float right = input != nullptr ? input[frame * 2 + 1] : 0.0f;

		float wetLeft = 0.0f;
		float wetRight = 0.0f;
		m_core.ProcessFrame(left, right, gains, smoothing, wetLeft, wetRight);

		output[frame * 2] = wetLeft * gain;
		output[frame * 2 + 1] = wetRight * gain;
	}

	m_gain = targetGain;
}

SteamAudioReverbVolume::SteamAudioReverbVolume(SteamAudioSystem& system, const AudioReverbVolumeDescription& description)
	:
	m_pSystem(&system),
	m_description(description)
{
	m_description.halfExtents = CheckHalfExtents(description.halfExtents);
	m_description.pose = SteamAudioConversions::CheckPose(description.pose);
	m_description.decayTime = CheckDecayTime(description.decayTime);
	m_description.damping = CheckUnitRange(description.damping, "Reverb volume damping has to be in range from 0 to 1");
	m_description.wetMix = CheckUnitRange(description.wetMix, "Reverb volume wet mix has to be in range from 0 to 1");
	m_description.fadeDistance = CheckFadeDistance(description.fadeDistance);
	m_description.reflectionsScale = CheckUnitRange(description.reflectionsScale, "Reverb volume reflections scale has to be in range from 0 to 1");

	system.RegisterReverbVolume(*this);
}

SteamAudioReverbVolume::~SteamAudioReverbVolume()
{
	if (m_pSystem != nullptr)
		Detach();
}

void SteamAudioReverbVolume::SetPose(const AudioPose& pose)
{
	CheckAttached();
	m_description.pose = SteamAudioConversions::CheckPose(pose);
}

AudioPose SteamAudioReverbVolume::GetPose() const
{
	CheckAttached();
	return m_description.pose;
}

void SteamAudioReverbVolume::SetHalfExtents(const DirectX::XMFLOAT3& halfExtents)
{
	CheckAttached();
	m_description.halfExtents = CheckHalfExtents(halfExtents);
}

DirectX::XMFLOAT3 SteamAudioReverbVolume::GetHalfExtents() const
{
	CheckAttached();
	return m_description.halfExtents;
}

void SteamAudioReverbVolume::SetDecayTime(float decayTime)
{
	CheckAttached();
	m_description.decayTime = CheckDecayTime(decayTime);
}

float SteamAudioReverbVolume::GetDecayTime() const
{
	CheckAttached();
	return m_description.decayTime;
}

void SteamAudioReverbVolume::SetDamping(float damping)
{
	CheckAttached();
	m_description.damping = CheckUnitRange(damping, "Reverb volume damping has to be in range from 0 to 1");
}

float SteamAudioReverbVolume::GetDamping() const
{
	CheckAttached();
	return m_description.damping;
}

void SteamAudioReverbVolume::SetWetMix(float wetMix)
{
	CheckAttached();
	m_description.wetMix = CheckUnitRange(wetMix, "Reverb volume wet mix has to be in range from 0 to 1");
}

float SteamAudioReverbVolume::GetWetMix() const
{
	CheckAttached();
	return m_description.wetMix;
}

void SteamAudioReverbVolume::SetFadeDistance(float fadeDistance)
{
	CheckAttached();
	m_description.fadeDistance = CheckFadeDistance(fadeDistance);
}

float SteamAudioReverbVolume::GetFadeDistance() const
{
	CheckAttached();
	return m_description.fadeDistance;
}

void SteamAudioReverbVolume::SetReflectionsScale(float reflectionsScale)
{
	CheckAttached();
	m_description.reflectionsScale = CheckUnitRange(reflectionsScale, "Reverb volume reflections scale has to be in range from 0 to 1");
}

float SteamAudioReverbVolume::GetReflectionsScale() const
{
	CheckAttached();
	return m_description.reflectionsScale;
}

void SteamAudioReverbVolume::SetPriority(int priority)
{
	CheckAttached();
	m_description.priority = priority;
}

int SteamAudioReverbVolume::GetPriority() const
{
	CheckAttached();
	return m_description.priority;
}

void SteamAudioReverbVolume::SetEnabled(bool isEnabled)
{
	CheckAttached();
	m_description.isEnabled = isEnabled;
}

bool SteamAudioReverbVolume::IsEnabled() const
{
	CheckAttached();
	return m_description.isEnabled;
}

float SteamAudioReverbVolume::EvaluateWeight(const DirectX::XMFLOAT3& listenerPosition) const noexcept
{
	if (!m_description.isEnabled)
		return 0.0f;

	const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(
		DirectX::XMLoadFloat3(&listenerPosition),
		DirectX::XMLoadFloat3(&m_description.pose.position));
	const DirectX::XMVECTOR inverseRotation = DirectX::XMQuaternionInverse(DirectX::XMLoadFloat4(&m_description.pose.rotation));

	DirectX::XMFLOAT3 local{};
	DirectX::XMStoreFloat3(&local, DirectX::XMVector3Rotate(offset, inverseRotation));

	const float dx = std::fabs(local.x) - m_description.halfExtents.x;
	const float dy = std::fabs(local.y) - m_description.halfExtents.y;
	const float dz = std::fabs(local.z) - m_description.halfExtents.z;

	const float ox = std::max(dx, 0.0f);
	const float oy = std::max(dy, 0.0f);
	const float oz = std::max(dz, 0.0f);

	const float outsideDist = std::sqrt(ox * ox + oy * oy + oz * oz);

	if (outsideDist <= 0.0f)
		return 1.0f;

	if (m_description.fadeDistance <= 0.0f || outsideDist >= m_description.fadeDistance)
		return 0.0f;

	const float t = 1.0f - outsideDist / m_description.fadeDistance;

	return t * t * (3.0f - 2.0f * t);
}

float SteamAudioReverbVolume::GetVolumeSize() const noexcept
{
	return 8.0f * m_description.halfExtents.x * m_description.halfExtents.y * m_description.halfExtents.z;
}

const AudioReverbVolumeDescription& SteamAudioReverbVolume::GetDescription() const noexcept
{
	return m_description;
}

void SteamAudioReverbVolume::Detach() noexcept
{
	m_pSystem->UnregisterReverbVolume(*this);
	m_pSystem = nullptr;
}

void SteamAudioReverbVolume::CheckAttached() const
{
	THROW_OBJECT_STATE_ERROR_IF("Audio reverb volume is detached, its audio system was destroyed", m_pSystem == nullptr);
}
