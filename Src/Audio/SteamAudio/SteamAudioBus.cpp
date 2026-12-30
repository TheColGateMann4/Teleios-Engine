#include "SteamAudioBus.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	float DecibelsToGain(float decibels) noexcept
	{
		return std::pow(10.0f, decibels / 20.0f);
	}
}

SteamAudioBusNode::SteamAudioBusNode(ma_node_graph& graph, const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize, bool hasLimiter)
	:
	m_clock(clock),
	m_sampleRate(sampleRate),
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

	delete m_pDuckingList.load();
}

SteamAudioEffectChain& SteamAudioBusNode::GetEffects()
{
	return m_effects;
}

void SteamAudioBusNode::SetGain(float gain)
{
	m_targetGain = gain;
}

void SteamAudioBusNode::SetDucking(const SteamAudioBusNode& trigger, const AudioDuckingDescription& description)
{
	const float thresholdLinear = DecibelsToGain(description.threshold);
	const float reductionLinear = DecibelsToGain(-description.reduction);
	const float attackCoeff = std::exp(-1.0f / (description.attack * static_cast<float>(m_sampleRate)));
	const float releaseCoeff = std::exp(-1.0f / (description.release * static_cast<float>(m_sampleRate)));

	const auto found = std::find_if(m_duckingEntries.begin(), m_duckingEntries.end(), [&trigger](const std::unique_ptr<DuckingEntry>& entry)
	{
		return entry->pTrigger == &trigger;
	});

	if (found != m_duckingEntries.end())
	{
		DuckingEntry& entry = **found;
		entry.description = description;
		entry.thresholdLinear.store(thresholdLinear, std::memory_order_relaxed);
		entry.reductionLinear.store(reductionLinear, std::memory_order_relaxed);
		entry.attackCoeff.store(attackCoeff, std::memory_order_relaxed);
		entry.releaseCoeff.store(releaseCoeff, std::memory_order_relaxed);
		entry.hold.store(description.hold, std::memory_order_relaxed);
		return;
	}

	m_duckingEntries.reserve(m_duckingEntries.size() + 1);
	m_duckingEntries.push_back(std::make_unique<DuckingEntry>(&trigger, description, thresholdLinear, reductionLinear, attackCoeff, releaseCoeff));

	PublishDucking();
}

void SteamAudioBusNode::RemoveDucking(const SteamAudioBusNode& trigger)
{
	const auto found = std::find_if(m_duckingEntries.begin(), m_duckingEntries.end(), [&trigger](const std::unique_ptr<DuckingEntry>& entry)
	{
		return entry->pTrigger == &trigger;
	});

	if (found == m_duckingEntries.end())
		return;

	// freed only after the audio thread can't see it
	std::unique_ptr<DuckingEntry> entry = std::move(*found);
	m_duckingEntries.erase(found);

	PublishDucking();
}

void SteamAudioBusNode::ClearDucking() noexcept
{
	const std::unique_ptr<DuckingList> old(m_pDuckingList.exchange(nullptr));

	m_clock.Wait();

	m_duckingEntries.clear();
}

void SteamAudioBusNode::SetPreset(AudioBusPreset preset, float fadeSeconds)
{
	if (m_preset == nullptr)
	{
		if (preset == AudioBusPreset::None)
			return;

		m_preset = std::make_unique<SteamAudioBusPreset>(m_sampleRate);
		m_preset->SetPreset(preset, fadeSeconds);
		m_pPreset.store(m_preset.get(), std::memory_order_release);
		return;
	}

	m_preset->SetPreset(preset, fadeSeconds);
}

float SteamAudioBusNode::GetLevel() const noexcept
{
	return m_level.load(std::memory_order_relaxed);
}

void SteamAudioBusNode::PublishDucking()
{
	std::unique_ptr<DuckingList> list = std::make_unique<DuckingList>();

	for (const std::unique_ptr<DuckingEntry>& entry : m_duckingEntries)
		list->push_back(entry.get());

	const std::unique_ptr<DuckingList> old(m_pDuckingList.exchange(list.release()));

	m_clock.Wait();
}

void SteamAudioBusNode::Process(const float* input, float* output, unsigned int frameCount) noexcept
{
	if (frameCount == 0)
		return;

	if (input != nullptr)
		std::copy(input, input + static_cast<size_t>(frameCount) * 2, output);
	else
		std::fill(output, output + static_cast<size_t>(frameCount) * 2, 0.0f);

	m_effects.Process(output, frameCount);

	if (SteamAudioBusPreset* pPreset = m_pPreset.load(std::memory_order_acquire))
		pPreset->Process(output, frameCount);

	const DuckingList* pDuckingList = m_pDuckingList.load(std::memory_order_acquire);

	if (pDuckingList != nullptr && !pDuckingList->empty())
	{
		const float dt = static_cast<float>(frameCount) / static_cast<float>(m_sampleRate);

		for (DuckingEntry* pEntry : *pDuckingList)
		{
			const float level = pEntry->pTrigger->GetLevel();
			const float thresholdLinear = pEntry->thresholdLinear.load(std::memory_order_relaxed);
			const float reductionLinear = pEntry->reductionLinear.load(std::memory_order_relaxed);
			const float holdSeconds = pEntry->hold.load(std::memory_order_relaxed);

			float entryTarget = 1.0f;

			if (level > thresholdLinear)
			{
				pEntry->holdRemaining = holdSeconds;
				entryTarget = reductionLinear;
			}
			else if (pEntry->holdRemaining > 0.0f)
			{
				pEntry->holdRemaining = std::max(0.0f, pEntry->holdRemaining - dt);
				entryTarget = reductionLinear;
			}

			pEntry->blockTarget = entryTarget;
			pEntry->blockCoeff = entryTarget < pEntry->gain
				? pEntry->attackCoeff.load(std::memory_order_relaxed)
				: pEntry->releaseCoeff.load(std::memory_order_relaxed);
		}
	}

	const float target = m_targetGain;

	if (m_gain < 0.0f)
		m_gain = target;

	const float step = (target - m_gain) / static_cast<float>(frameCount);

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		float duckingGain = 1.0f;

		if (pDuckingList != nullptr)
			for (DuckingEntry* pEntry : *pDuckingList)
			{
				pEntry->gain = pEntry->blockTarget + (pEntry->gain - pEntry->blockTarget) * pEntry->blockCoeff;
				duckingGain *= pEntry->gain;
			}

		const float gain = (m_gain + step * static_cast<float>(frame + 1)) * duckingGain;

		output[frame * 2] *= gain;
		output[frame * 2 + 1] *= gain;
	}

	m_gain = target;

	double sumSquares = 0.0;

	for (unsigned int i = 0; i < frameCount * 2; i++)
	{
		const float sample = output[i];
		sumSquares += static_cast<double>(sample) * static_cast<double>(sample);
	}

	const float rms = static_cast<float>(std::sqrt(sumSquares / static_cast<double>(frameCount * 2)));
	m_level.store(rms, std::memory_order_relaxed);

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

void SteamAudioBus::SetDucking(const AudioBus& triggerBus, const AudioDuckingDescription& description)
{
	CheckAttached();

	const SteamAudioBus* pTrigger = dynamic_cast<const SteamAudioBus*>(&triggerBus);
	THROW_INTERNAL_ERROR_IF("Trigger bus belongs to another audio system", pTrigger == nullptr || !pTrigger->BelongsTo(*m_pSystem));
	THROW_INTERNAL_ERROR_IF("Audio bus can't duck itself", pTrigger == this);

	THROW_INTERNAL_ERROR_IF("Ducking threshold has to be finite", !std::isfinite(description.threshold));
	THROW_INTERNAL_ERROR_IF("Ducking reduction has to be zero or positive", !(description.reduction >= 0.0f) || !std::isfinite(description.reduction));
	THROW_INTERNAL_ERROR_IF("Ducking attack has to be positive", !(description.attack > 0.0f) || !std::isfinite(description.attack));
	THROW_INTERNAL_ERROR_IF("Ducking release has to be positive", !(description.release > 0.0f) || !std::isfinite(description.release));
	THROW_INTERNAL_ERROR_IF("Ducking hold has to be zero or positive", !(description.hold >= 0.0f) || !std::isfinite(description.hold));

	m_node->SetDucking(pTrigger->GetNode(), description);
}

void SteamAudioBus::RemoveDucking(const AudioBus& triggerBus)
{
	CheckAttached();

	const SteamAudioBus* pTrigger = dynamic_cast<const SteamAudioBus*>(&triggerBus);
	THROW_INTERNAL_ERROR_IF("Trigger bus belongs to another audio system", pTrigger == nullptr || !pTrigger->BelongsTo(*m_pSystem));

	m_node->RemoveDucking(pTrigger->GetNode());
}

void SteamAudioBus::SetPreset(AudioBusPreset preset, float fadeSeconds)
{
	CheckAttached();
	THROW_INTERNAL_ERROR_IF("Audio preset fade time has to be zero or positive", !(fadeSeconds >= 0.0f) || !std::isfinite(fadeSeconds));
	THROW_INTERNAL_ERROR_IF("Unknown audio bus preset",
		preset != AudioBusPreset::None && preset != AudioBusPreset::Underwater && preset != AudioBusPreset::Deafened);

	m_preset = preset;
	m_node->SetPreset(preset, fadeSeconds);
}

AudioBusPreset SteamAudioBus::GetPreset() const
{
	CheckAttached();

	return m_preset;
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

const SteamAudioBusNode& SteamAudioBus::GetNode() const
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
