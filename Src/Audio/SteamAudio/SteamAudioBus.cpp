#include "SteamAudioBus.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

SteamAudioBusNode::SteamAudioBusNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize, bool hasLimiter)
	:
	m_clock(clock),
	m_effects(clock, sampleRate, frameSize)
{
	if (hasLimiter)
		m_limiter.emplace(sampleRate);

	Initialize(graph, true);
}

SteamAudioBusNode::~SteamAudioBusNode()
{
	Disconnect();
	m_clock.Wait();
}

SteamAudioEffectChain& SteamAudioBusNode::GetEffects()
{
	return m_effects;
}

void SteamAudioBusNode::SetGain(float gain)
{
	m_targetGain = gain;
}

void SteamAudioBusNode::Process(const float* input, float* output, unsigned int frameCount) noexcept
{
	if (input != nullptr)
		std::copy(input, input + static_cast<size_t>(frameCount) * 2, output);
	else
		std::fill(output, output + static_cast<size_t>(frameCount) * 2, 0.0f);

	m_effects.Process(output, frameCount);

	const float target = m_targetGain;

	if (m_gain < 0.0f)
		m_gain = target;

	const float step = (target - m_gain) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		const float gain = m_gain + step * static_cast<float>(frame + 1);

		output[frame * 2] *= gain;
		output[frame * 2 + 1] *= gain;
	}

	m_gain = target;

	if (m_limiter)
		m_limiter->Process(output, frameCount);
}

SteamAudioBus::SteamAudioBus(SteamAudioSystem& system, const std::string& name, SteamAudioBus* pParent)
	:
	m_pSystem(&system),
	m_pParent(pParent),
	m_node(system.CreateBusNode(pParent == nullptr)),
	m_name(name)
{
	if (pParent != nullptr)
		m_node->ConnectTo(pParent->GetNode());
}

SteamAudioBus::~SteamAudioBus()
{
	if (m_pSystem != nullptr)
		m_pSystem->RemoveBus(*this);
}

void SteamAudioBus::SetVolume(float volume)
{
	CheckAttached();
	THROW_INTERNAL_ERROR_IF("Audio volume has to be zero or positive", !(volume >= 0.0f) || !std::isfinite(volume));

	m_volume = volume;
	m_node->SetGain(m_isMuted ? 0.0f : m_volume);
}

float SteamAudioBus::GetVolume() const
{
	CheckAttached();

	return m_volume;
}

void SteamAudioBus::SetMuted(bool muted)
{
	CheckAttached();

	m_isMuted = muted;
	m_node->SetGain(m_isMuted ? 0.0f : m_volume);
}

bool SteamAudioBus::IsMuted() const
{
	CheckAttached();

	return m_isMuted;
}

void SteamAudioBus::AddEffect(std::shared_ptr<AudioEffect> effect)
{
	CheckAttached();

	m_node->GetEffects().Add(std::move(effect));
}

void SteamAudioBus::RemoveEffect(const AudioEffect& effect)
{
	CheckAttached();

	m_node->GetEffects().Remove(effect);
}

const std::string& SteamAudioBus::GetName() const
{
	CheckAttached();

	return m_name;
}

bool SteamAudioBus::BelongsTo(const SteamAudioSystem& system) const
{
	return m_pSystem == &system;
}

SteamAudioBusNode& SteamAudioBus::GetNode()
{
	return *m_node;
}

SteamAudioBus* SteamAudioBus::GetParent() const
{
	return m_pParent;
}

void SteamAudioBus::SetParent(SteamAudioBus& parent)
{
	m_pParent = &parent;
	m_node->ConnectTo(parent.GetNode());
}

void SteamAudioBus::Detach()
{
	m_node.reset();
	m_pSystem = nullptr;
	m_pParent = nullptr;
}

void SteamAudioBus::CheckAttached() const
{
	THROW_OBJECT_STATE_ERROR_IF("Audio bus is detached, its audio system was destroyed", m_pSystem == nullptr);
}
