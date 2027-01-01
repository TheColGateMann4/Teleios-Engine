#include "SteamAudioDsp.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <thread>

namespace
{
	float DecibelsToGain(float decibels) noexcept
	{
		return std::pow(10.0f, decibels / 20.0f);
	}

	// second order low or high pass
	class FilterProcessor : public SteamAudioProcessor
	{
	public:
		FilterProcessor(const AudioEffect& effect, bool isHighPass, unsigned int sampleRate)
			:
			m_isHighPass(isHighPass),
			m_sampleRate(static_cast<float>(sampleRate))
		{
			m_pLowPass = isHighPass ? nullptr : static_cast<const AudioLowPassEffect*>(&effect);
			m_pHighPass = isHighPass ? static_cast<const AudioHighPassEffect*>(&effect) : nullptr;
		}

	public:
		virtual void Process(float* samples, unsigned int frameCount) noexcept override
		{
			const float requested = m_isHighPass ? m_pHighPass->GetCutoff() : m_pLowPass->GetCutoff();
			const float target = std::clamp(requested, 1.0f, m_sampleRate * 0.45f);

			for (unsigned int start = 0; start < frameCount; start += stepSize)
			{
				// cutoff glides in small steps, on a logarithmic scale
				const float cutoff = m_cutoff == 0.0f ? target : m_cutoff * std::pow(target / m_cutoff, 0.1f);

				if (cutoff != m_cutoff)
					SetCoefficients(cutoff);

				const unsigned int end = std::min(start + stepSize, frameCount);

				for (unsigned int frame = start; frame < end; frame++)
					for (unsigned int channel = 0; channel < 2; channel++)
					{
						const float input = samples[frame * 2 + channel];
						const float output = m_b0 * input + m_state[channel][0];

						m_state[channel][0] = m_b1 * input - m_a1 * output + m_state[channel][1];
						m_state[channel][1] = m_b2 * input - m_a2 * output;

						samples[frame * 2 + channel] = output;
					}
			}
		}

		virtual void Reset() noexcept override
		{
			for (auto& channel : m_state)
				channel[0] = channel[1] = 0.0f;

			m_cutoff = 0.0f;
		}

		virtual unsigned int GetTailFrames() const noexcept override
		{
			return static_cast<unsigned int>(m_sampleRate * 0.05f);
		}

	private:
		void SetCoefficients(float cutoff) noexcept
		{
			const float omega = 2.0f * _pi * cutoff / m_sampleRate;
			const float cosine = std::cos(omega);
			const float alpha = std::sin(omega) * 0.70710678f; // butterworth

			const float a0 = 1.0f + alpha;
			const float edge = m_isHighPass ? (1.0f + cosine) : (1.0f - cosine);

			m_b0 = edge * 0.5f / a0;
			m_b1 = (m_isHighPass ? -edge : edge) / a0;
			m_b2 = m_b0;
			m_a1 = -2.0f * cosine / a0;
			m_a2 = (1.0f - alpha) / a0;

			m_cutoff = cutoff;
		}

	private:
		static constexpr unsigned int stepSize = 32;

		const AudioLowPassEffect* m_pLowPass = nullptr;
		const AudioHighPassEffect* m_pHighPass = nullptr;
		const bool m_isHighPass;
		const float m_sampleRate;

		float m_cutoff = 0.0f;
		float m_b0 = 0.0f, m_b1 = 0.0f, m_b2 = 0.0f, m_a1 = 0.0f, m_a2 = 0.0f;
		float m_state[2][2] = {};
	};

	class EchoProcessor : public SteamAudioProcessor
	{
	public:
		EchoProcessor(const AudioEchoEffect& effect, unsigned int sampleRate)
			:
			m_effect(effect),
			m_sampleRate(static_cast<float>(sampleRate)),
			m_length(static_cast<unsigned int>(AudioEchoEffect::maxDelay * static_cast<float>(sampleRate)) + 4),
			m_buffer(static_cast<size_t>(m_length) * 2, 0.0f)
		{

		}

	public:
		virtual void Process(float* samples, unsigned int frameCount) noexcept override
		{
			const float targetDelay = m_effect.GetDelay() * m_sampleRate;
			const float feedback = m_effect.GetFeedback();
			const float mix = m_effect.GetMix();

			if (m_delay == 0.0f)
			{
				m_delay = targetDelay;
				m_feedback = feedback;
				m_mix = mix;
			}

			const float feedbackStep = (feedback - m_feedback) / static_cast<float>(frameCount);
			const float mixStep = (mix - m_mix) / static_cast<float>(frameCount);

			for (unsigned int frame = 0; frame < frameCount; frame++)
			{
				m_feedback += feedbackStep;
				m_mix += mixStep;
				m_delay += (targetDelay - m_delay) * 0.001f;

				float readPosition = static_cast<float>(m_position) - m_delay;

				if (readPosition < 0.0f)
					readPosition += static_cast<float>(m_length);

				const unsigned int first = static_cast<unsigned int>(readPosition) % m_length;
				const unsigned int second = (first + 1) % m_length;
				const float fraction = readPosition - std::floor(readPosition);

				for (unsigned int channel = 0; channel < 2; channel++)
				{
					const float input = samples[frame * 2 + channel];
					const float delayed = m_buffer[first * 2 + channel] * (1.0f - fraction) + m_buffer[second * 2 + channel] * fraction;

					m_buffer[m_position * 2 + channel] = input + delayed * m_feedback;
					samples[frame * 2 + channel] = input + (delayed - input) * m_mix;
				}

				m_position = (m_position + 1) % m_length;
			}
		}

		virtual void Reset() noexcept override
		{
			std::fill(m_buffer.begin(), m_buffer.end(), 0.0f);
			m_delay = 0.0f;
		}

		virtual unsigned int GetTailFrames() const noexcept override
		{
			const float feedback = m_effect.GetFeedback();

			// repeats until the echo falls by 60 dB
			const float repeats = feedback > 0.001f ? std::ceil(std::log(0.001f) / std::log(feedback)) + 1.0f : 1.0f;
			const float seconds = std::min(m_effect.GetDelay() * repeats, 60.0f);

			return static_cast<unsigned int>(seconds * m_sampleRate);
		}

	private:
		const AudioEchoEffect& m_effect;
		const float m_sampleRate;
		const unsigned int m_length;
		std::vector<float> m_buffer;

		unsigned int m_position = 0;
		float m_delay = 0.0f;
		float m_feedback = 0.0f;
		float m_mix = 0.0f;
	};

	// feedback delay network of 8 lines, mixed by a Hadamard matrix
	class ReverbProcessor : public SteamAudioProcessor
	{
	public:
		ReverbProcessor(const AudioReverbEffect& effect, unsigned int sampleRate)
			:
			m_effect(effect),
			m_core(sampleRate)
		{

		}

	public:
		virtual void Process(float* samples, unsigned int frameCount) noexcept override
		{
			const float decayTime = m_effect.GetDecayTime();
			const float smoothing = 1.0f - 0.9f * m_effect.GetDamping();
			const float mix = m_effect.GetMix();

			if (m_mix < 0.0f)
				m_mix = mix;

			const float mixStep = (mix - m_mix) / static_cast<float>(frameCount);

			float gains[SteamAudioReverbCore::lineCount];
			m_core.ComputeGains(decayTime, gains);

			for (unsigned int frame = 0; frame < frameCount; frame++)
			{
				m_mix += mixStep;

				const float left = samples[frame * 2];
				const float right = samples[frame * 2 + 1];

				float wetLeft = 0.0f;
				float wetRight = 0.0f;
				m_core.ProcessFrame(left, right, gains, smoothing, wetLeft, wetRight);

				samples[frame * 2] = left + (wetLeft - left) * m_mix;
				samples[frame * 2 + 1] = right + (wetRight - right) * m_mix;
			}
		}

		virtual void Reset() noexcept override
		{
			m_core.Reset();
			m_mix = -1.0f;
		}

		virtual unsigned int GetTailFrames() const noexcept override
		{
			return m_core.GetTailFrames(m_effect.GetDecayTime());
		}

	private:
		const AudioReverbEffect& m_effect;
		SteamAudioReverbCore m_core;
		float m_mix = -1.0f; // negative: not processed yet
	};

	// both channels are turned down by the same amount, so the image does not move
	class CompressorProcessor : public SteamAudioProcessor
	{
	public:
		CompressorProcessor(const AudioCompressorEffect& effect, unsigned int sampleRate)
			:
			m_effect(effect),
			m_sampleRate(static_cast<float>(sampleRate))
		{

		}

	public:
		virtual void Process(float* samples, unsigned int frameCount) noexcept override
		{
			const float threshold = m_effect.GetThreshold();
			const float slope = 1.0f - 1.0f / m_effect.GetRatio();
			const float attack = GetCoefficient(m_effect.GetAttack());
			const float release = GetCoefficient(m_effect.GetRelease());
			const float makeupGain = m_effect.GetMakeupGain();

			if (!m_hasMakeupGain)
			{
				m_makeupGain = makeupGain;
				m_hasMakeupGain = true;
			}

			const float makeupStep = (makeupGain - m_makeupGain) / static_cast<float>(frameCount);

			for (unsigned int frame = 0; frame < frameCount; frame++)
			{
				m_makeupGain += makeupStep;

				const float peak = std::max(std::fabs(samples[frame * 2]), std::fabs(samples[frame * 2 + 1]));
				const float over = 20.0f * std::log10(std::max(peak, 1.0e-6f)) - threshold;
				const float wanted = std::max(over, 0.0f) * slope;

				m_reduction = wanted + (m_reduction - wanted) * (wanted > m_reduction ? attack : release);

				const float gain = DecibelsToGain(m_makeupGain - m_reduction);

				samples[frame * 2] *= gain;
				samples[frame * 2 + 1] *= gain;
			}
		}

		virtual void Reset() noexcept override
		{
			m_reduction = 0.0f;
			m_hasMakeupGain = false;
		}

		virtual unsigned int GetTailFrames() const noexcept override
		{
			return 0;
		}

	private:
		float GetCoefficient(float seconds) const noexcept
		{
			return seconds > 0.0f ? std::exp(-1.0f / (seconds * m_sampleRate)) : 0.0f;
		}

	private:
		const AudioCompressorEffect& m_effect;
		const float m_sampleRate;

		float m_reduction = 0.0f; // dB
		float m_makeupGain = 0.0f;
		bool m_hasMakeupGain = false;
	};

	class DistortionProcessor : public SteamAudioProcessor
	{
	public:
		DistortionProcessor(const AudioDistortionEffect& effect)
			:
			m_effect(effect)
		{

		}

	public:
		virtual void Process(float* samples, unsigned int frameCount) noexcept override
		{
			const float drive = m_effect.GetDrive();
			const float mix = m_effect.GetMix();

			if (m_drive == 0.0f)
			{
				m_drive = drive;
				m_mix = mix;
			}

			const float driveStep = (drive - m_drive) / static_cast<float>(frameCount);
			const float mixStep = (mix - m_mix) / static_cast<float>(frameCount);

			for (unsigned int frame = 0; frame < frameCount; frame++)
			{
				m_drive += driveStep;
				m_mix += mixStep;

				const float scale = 1.0f / std::tanh(m_drive);

				for (unsigned int channel = 0; channel < 2; channel++)
				{
					float& sample = samples[frame * 2 + channel];
					sample += (std::tanh(sample * m_drive) * scale - sample) * m_mix;
				}
			}
		}

		virtual void Reset() noexcept override
		{
			m_drive = 0.0f;
		}

		virtual unsigned int GetTailFrames() const noexcept override
		{
			return 0;
		}

	private:
		const AudioDistortionEffect& m_effect;

		float m_drive = 0.0f;
		float m_mix = 0.0f;
	};

	std::unique_ptr<SteamAudioProcessor> CreateProcessor(const AudioEffect& effect, unsigned int sampleRate)
	{
		switch (effect.GetType())
		{
			case AudioEffectType::LowPass:
				return std::make_unique<FilterProcessor>(effect, false, sampleRate);
			case AudioEffectType::HighPass:
				return std::make_unique<FilterProcessor>(effect, true, sampleRate);
			case AudioEffectType::Echo:
				return std::make_unique<EchoProcessor>(static_cast<const AudioEchoEffect&>(effect), sampleRate);
			case AudioEffectType::Reverb:
				return std::make_unique<ReverbProcessor>(static_cast<const AudioReverbEffect&>(effect), sampleRate);
			case AudioEffectType::Compressor:
				return std::make_unique<CompressorProcessor>(static_cast<const AudioCompressorEffect&>(effect), sampleRate);
			case AudioEffectType::Distortion:
				return std::make_unique<DistortionProcessor>(static_cast<const AudioDistortionEffect&>(effect));
		}

		THROW_INTERNAL_ERROR("Unknown audio effect type");
	}
}

void SteamAudioRenderClock::BeginBlock() noexcept
{
	m_sequence.fetch_add(1);
}

void SteamAudioRenderClock::EndBlock() noexcept
{
	m_sequence.fetch_add(1);
}

void SteamAudioRenderClock::Wait() const noexcept
{
	const unsigned long long sequence = m_sequence.load();

	if (sequence % 2 == 0)
		return;

	while (m_sequence.load() == sequence)
		std::this_thread::yield();
}

SteamAudioEffectChain::SteamAudioEffectChain(const SteamAudioRenderClock& clock, unsigned int sampleRate, unsigned int frameSize)
	:
	m_clock(clock),
	m_sampleRate(sampleRate),
	m_frameSize(frameSize)
{

}

SteamAudioEffectChain::~SteamAudioEffectChain()
{
	// the owner removes the chain from the audio thread first
	delete m_pList.load();

	for (const std::unique_ptr<Entry>& entry : m_entries)
		entry->effect->Detach();
}

void SteamAudioEffectChain::Add(std::shared_ptr<AudioEffect> effect)
{
	THROW_INTERNAL_ERROR_IF("Audio effect can't be null", effect == nullptr);

	std::unique_ptr<Entry> entry = std::make_unique<Entry>();
	entry->processor = CreateProcessor(*effect, m_sampleRate);
	entry->dry.resize(static_cast<size_t>(m_frameSize) * 2);
	entry->wet = effect->IsEnabled() ? 1.0f : 0.0f;

	m_entries.reserve(m_entries.size() + 1);

	effect->Attach();
	entry->effect = std::move(effect);
	m_entries.push_back(std::move(entry));

	Publish();
}

void SteamAudioEffectChain::Remove(const AudioEffect& effect)
{
	const auto found = std::find_if(m_entries.begin(), m_entries.end(), [&effect](const std::unique_ptr<Entry>& entry) { return entry->effect.get() == &effect; });

	THROW_INTERNAL_ERROR_IF("Audio effect is not part of this chain", found == m_entries.end());

	// freed only after the audio thread can't see it
	std::unique_ptr<Entry> entry = std::move(*found);
	m_entries.erase(found);

	Publish();

	entry->effect->Detach();
}

size_t SteamAudioEffectChain::GetCount() const
{
	return m_entries.size();
}

void SteamAudioEffectChain::Publish()
{
	std::unique_ptr<List> list = std::make_unique<List>();

	for (const std::unique_ptr<Entry>& entry : m_entries)
		list->push_back(entry.get());

	const std::unique_ptr<List> old(m_pList.exchange(list.release()));

	m_clock.Wait();
}

void SteamAudioEffectChain::Process(float* samples, unsigned int frameCount) noexcept
{
	const List* pList = m_pList.load();

	if (pList == nullptr || frameCount == 0 || frameCount > m_frameSize)
		return;

	for (Entry* pEntry : *pList)
	{
		const float target = pEntry->effect->IsEnabled() ? 1.0f : 0.0f;

		if (target == 0.0f && pEntry->wet == 0.0f)
		{
			if (!pEntry->isReset)
			{
				pEntry->processor->Reset();
				pEntry->isReset = true;
			}

			continue;
		}

		pEntry->isReset = false;

		const bool isChanging = target != pEntry->wet;

		if (isChanging)
			std::copy(samples, samples + frameCount * 2, pEntry->dry.begin());

		pEntry->processor->Process(samples, frameCount);

		if (isChanging)
		{
			const float step = (target - pEntry->wet) / static_cast<float>(frameCount);

			for (unsigned int frame = 0; frame < frameCount; frame++)
			{
				const float wet = pEntry->wet + step * static_cast<float>(frame + 1);

				for (unsigned int channel = 0; channel < 2; channel++)
				{
					const size_t index = static_cast<size_t>(frame) * 2 + channel;
					samples[index] = pEntry->dry[index] + (samples[index] - pEntry->dry[index]) * wet;
				}
			}

			pEntry->wet = target;
		}
	}
}

void SteamAudioEffectChain::Reset() noexcept
{
	if (const List* pList = m_pList.load())
		for (Entry* pEntry : *pList)
		{
			pEntry->processor->Reset();
			pEntry->isReset = true;
		}
}

unsigned int SteamAudioEffectChain::GetTailFrames() const noexcept
{
	unsigned int frames = 0;

	if (const List* pList = m_pList.load())
		for (const Entry* pEntry : *pList)
			if (pEntry->effect->IsEnabled())
				frames += pEntry->processor->GetTailFrames();

	return frames;
}

SteamAudioLimiter::SteamAudioLimiter(unsigned int sampleRate)
	:
	m_release(1.0f - std::exp(-1.0f / (0.1f * static_cast<float>(sampleRate))))
{

}

void SteamAudioLimiter::Process(float* samples, unsigned int frameCount) noexcept
{
	constexpr float ceiling = 0.98f;

	for (unsigned int frame = 0; frame < frameCount; frame++)
	{
		float& left = samples[frame * 2];
		float& right = samples[frame * 2 + 1];

		if (!std::isfinite(left) || !std::isfinite(right))
			left = right = 0.0f;

		const float peak = std::max(std::fabs(left), std::fabs(right));

		// gain drops at once and comes back slowly
		m_gain += (1.0f - m_gain) * m_release;

		if (peak * m_gain > ceiling)
			m_gain = ceiling / peak;

		left *= m_gain;
		right *= m_gain;
	}
}

SteamAudioReverbCore::SteamAudioReverbCore(unsigned int sampleRate)
	:
	m_sampleRate(static_cast<float>(sampleRate))
{
	// lengths in samples at 48 kHz, chosen to share no common factors
	constexpr unsigned int lengths[lineCount] = { 1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797 };

	for (unsigned int line = 0; line < lineCount; line++)
		m_lines[line].resize(static_cast<size_t>(static_cast<float>(lengths[line]) * m_sampleRate / 48000.0f) + 1, 0.0f);
}

void SteamAudioReverbCore::ProcessFrame(float left, float right, const float (&gains)[lineCount], float smoothing, float& wetLeft, float& wetRight) noexcept
{
	float values[lineCount];

	for (unsigned int line = 0; line < lineCount; line++)
	{
		m_filters[line] += (m_lines[line][m_positions[line]] - m_filters[line]) * smoothing;
		values[line] = m_filters[line] * gains[line];
	}

	wetLeft = (values[0] - values[1] + values[2] - values[3] + values[4] - values[5] + values[6] - values[7]) * 0.5f;
	wetRight = (values[0] + values[1] - values[2] - values[3] + values[4] + values[5] - values[6] - values[7]) * 0.5f;

	for (unsigned int half = 1; half < lineCount; half *= 2)
		for (unsigned int start = 0; start < lineCount; start += half * 2)
			for (unsigned int i = start; i < start + half; i++)
			{
				const float a = values[i];
				const float b = values[i + half];

				values[i] = a + b;
				values[i + half] = a - b;
			}

	for (unsigned int line = 0; line < lineCount; line++)
	{
		// even lines take the left input, odd lines the right one
		const float input = (line % 2 == 0 ? left : right) * 0.5f;

		m_lines[line][m_positions[line]] = input + values[line] * 0.35355339f; // 1 / sqrt(8)
		m_positions[line] = (m_positions[line] + 1) % static_cast<unsigned int>(m_lines[line].size());
	}
}

void SteamAudioReverbCore::ComputeGains(float decayTime, float (&gains)[lineCount]) const noexcept
{
	for (unsigned int line = 0; line < lineCount; line++)
		gains[line] = std::pow(10.0f, -3.0f * static_cast<float>(m_lines[line].size()) / (decayTime * m_sampleRate));
}

void SteamAudioReverbCore::Reset() noexcept
{
	for (std::vector<float>& line : m_lines)
		std::fill(line.begin(), line.end(), 0.0f);

	std::fill(std::begin(m_positions), std::end(m_positions), 0u);
	std::fill(std::begin(m_filters), std::end(m_filters), 0.0f);
}

unsigned int SteamAudioReverbCore::GetTailFrames(float decayTime) const noexcept
{
	return static_cast<unsigned int>(decayTime * m_sampleRate * 1.2f);
}

SteamAudioBusPreset::SteamAudioBusPreset(unsigned int sampleRate)
	:
	m_sampleRate(static_cast<float>(sampleRate)),
	m_reverb(sampleRate)
{

}

void SteamAudioBusPreset::SetPreset(AudioBusPreset preset, float fadeSeconds)
{
	m_fadeSeconds.store(fadeSeconds, std::memory_order_relaxed);

	switch (preset)
	{
		case AudioBusPreset::None:
			// keep previous target parameters so fading to dry opens smoothly without snapping
			m_targetMix.store(0.0f, std::memory_order_release);
			break;

		case AudioBusPreset::Underwater:
			m_targetCutoff.store(500.0f, std::memory_order_relaxed);
			m_targetGain.store(0.71f, std::memory_order_relaxed); // -3 dB
			m_targetDecayTime.store(0.8f, std::memory_order_relaxed);
			m_targetDamping.store(0.85f, std::memory_order_relaxed);
			m_targetWetMix.store(0.22f, std::memory_order_relaxed);
			m_targetMix.store(1.0f, std::memory_order_release);
			break;

		case AudioBusPreset::Deafened:
			m_targetCutoff.store(320.0f, std::memory_order_relaxed);
			m_targetGain.store(0.20f, std::memory_order_relaxed); // -14 dB
			m_targetDecayTime.store(1.0f, std::memory_order_relaxed);
			m_targetDamping.store(0.90f, std::memory_order_relaxed);
			m_targetWetMix.store(0.15f, std::memory_order_relaxed);
			m_targetMix.store(1.0f, std::memory_order_release);
			break;
	}
}

void SteamAudioBusPreset::Process(float* samples, unsigned int frameCount) noexcept
{
	if (frameCount == 0)
		return;

	const float targetMix = m_targetMix.load(std::memory_order_acquire);

	if (m_mix <= 0.0f && targetMix <= 0.0f)
		return;

	const float fadeSeconds = m_fadeSeconds.load(std::memory_order_relaxed);
	const float targetCutoff = std::clamp(m_targetCutoff.load(std::memory_order_relaxed), 1.0f, m_sampleRate * 0.45f);
	const float targetGain = m_targetGain.load(std::memory_order_relaxed);
	const float targetDecayTime = m_targetDecayTime.load(std::memory_order_relaxed);
	const float targetDamping = m_targetDamping.load(std::memory_order_relaxed);
	const float targetWetMix = m_targetWetMix.load(std::memory_order_relaxed);

	float mixStep = 0.0f;

	if (fadeSeconds <= 0.0f)
	{
		m_mix = targetMix;

		if (m_mix <= 0.0f && targetMix <= 0.0f)
		{
			Reset();
			return;
		}

		m_gain = targetGain;
		m_wetMix = targetWetMix;
		m_hasState = true;
	}
	else
	{
		mixStep = 1.0f / (fadeSeconds * m_sampleRate);

		if (!m_hasState)
		{
			m_gain = targetGain;
			m_wetMix = targetWetMix;
			m_hasState = true;
		}
	}

	const float gainStep = (targetGain - m_gain) / static_cast<float>(frameCount);
	const float wetMixStep = (targetWetMix - m_wetMix) / static_cast<float>(frameCount);
	const float smoothing = 1.0f - 0.9f * targetDamping;

	float gains[SteamAudioReverbCore::lineCount];
	m_reverb.ComputeGains(targetDecayTime, gains);

	for (unsigned int start = 0; start < frameCount; start += stepSize)
	{
		const float cutoff = (m_cutoff == 0.0f || fadeSeconds <= 0.0f) ? targetCutoff : m_cutoff * std::pow(targetCutoff / m_cutoff, 0.1f);

		if (cutoff != m_cutoff)
			SetCoefficients(cutoff);

		const unsigned int end = std::min(start + stepSize, frameCount);

		for (unsigned int frame = start; frame < end; frame++)
		{
			m_gain += gainStep;
			m_wetMix += wetMixStep;

			if (mixStep > 0.0f)
			{
				if (m_mix < targetMix)
					m_mix = std::min(targetMix, m_mix + mixStep);
				else if (m_mix > targetMix)
					m_mix = std::max(targetMix, m_mix - mixStep);
			}

			const float dryLeft = samples[frame * 2];
			const float dryRight = samples[frame * 2 + 1];

			const float lpLeft = m_b0 * dryLeft + m_state[0][0];
			m_state[0][0] = m_b1 * dryLeft - m_a1 * lpLeft + m_state[0][1];
			m_state[0][1] = m_b2 * dryLeft - m_a2 * lpLeft;

			const float lpRight = m_b0 * dryRight + m_state[1][0];
			m_state[1][0] = m_b1 * dryRight - m_a1 * lpRight + m_state[1][1];
			m_state[1][1] = m_b2 * dryRight - m_a2 * lpRight;

			float reverbLeft = 0.0f;
			float reverbRight = 0.0f;
			m_reverb.ProcessFrame(lpLeft, lpRight, gains, smoothing, reverbLeft, reverbRight);

			const float wetLeft = (lpLeft + (reverbLeft - lpLeft) * m_wetMix) * m_gain;
			const float wetRight = (lpRight + (reverbRight - lpRight) * m_wetMix) * m_gain;

			samples[frame * 2] = dryLeft + (wetLeft - dryLeft) * m_mix;
			samples[frame * 2 + 1] = dryRight + (wetRight - dryRight) * m_mix;
		}
	}

	if (m_mix <= 0.0f && targetMix <= 0.0f)
		Reset();
}

void SteamAudioBusPreset::Reset() noexcept
{
	m_reverb.Reset();
	m_mix = 0.0f;
	m_cutoff = 0.0f;
	m_gain = 1.0f;
	m_wetMix = 0.0f;
	m_hasState = false;

	m_b0 = 0.0f;
	m_b1 = 0.0f;
	m_b2 = 0.0f;
	m_a1 = 0.0f;
	m_a2 = 0.0f;

	for (auto& channel : m_state)
		channel[0] = channel[1] = 0.0f;
}

void SteamAudioBusPreset::SetCoefficients(float cutoff) noexcept
{
	const float omega = 2.0f * _pi * cutoff / m_sampleRate;
	const float cosine = std::cos(omega);
	const float alpha = std::sin(omega) * 0.70710678f; // butterworth

	const float a0 = 1.0f + alpha;
	const float edge = 1.0f - cosine;

	m_b0 = edge * 0.5f / a0;
	m_b1 = edge / a0;
	m_b2 = m_b0;
	m_a1 = -2.0f * cosine / a0;
	m_a2 = (1.0f - alpha) / a0;

	m_cutoff = cutoff;
}
