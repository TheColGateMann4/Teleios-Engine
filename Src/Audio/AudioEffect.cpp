#include "AudioEffect.h"
#include "Macros/ErrorMacros.h"

namespace
{
	float CheckRange(float value, float minimum, float maximum, const char* message)
	{
		THROW_INTERNAL_ERROR_IF(message, !(value >= minimum && value <= maximum));

		return value;
	}

	float CheckCutoff(float cutoff)
	{
		return CheckRange(cutoff, 1.0f, 1000000.0f, "Cutoff of an audio filter has to be at least 1 Hz");
	}

	float CheckMix(float mix)
	{
		return CheckRange(mix, 0.0f, 1.0f, "Mix of an audio effect has to be in range from 0 to 1");
	}
}

AudioEffect::AudioEffect(AudioEffectType type)
	:
	m_type(type)
{

}

AudioEffectType AudioEffect::GetType() const
{
	return m_type;
}

void AudioEffect::SetEnabled(bool enabled)
{
	m_isEnabled = enabled;
}

bool AudioEffect::IsEnabled() const
{
	return m_isEnabled;
}

void AudioEffect::Attach()
{
	THROW_OBJECT_STATE_ERROR_IF("Audio effect already belongs to a chain", m_isAttached);

	m_isAttached = true;
}

void AudioEffect::Detach()
{
	m_isAttached = false;
}

AudioLowPassEffect::AudioLowPassEffect(float cutoff)
	:
	AudioEffect(AudioEffectType::LowPass)
{
	SetCutoff(cutoff);
}

void AudioLowPassEffect::SetCutoff(float cutoff)
{
	m_cutoff = CheckCutoff(cutoff);
}

float AudioLowPassEffect::GetCutoff() const
{
	return m_cutoff;
}

AudioHighPassEffect::AudioHighPassEffect(float cutoff)
	:
	AudioEffect(AudioEffectType::HighPass)
{
	SetCutoff(cutoff);
}

void AudioHighPassEffect::SetCutoff(float cutoff)
{
	m_cutoff = CheckCutoff(cutoff);
}

float AudioHighPassEffect::GetCutoff() const
{
	return m_cutoff;
}

AudioEchoEffect::AudioEchoEffect(float delay, float feedback, float mix)
	:
	AudioEffect(AudioEffectType::Echo)
{
	SetDelay(delay);
	SetFeedback(feedback);
	SetMix(mix);
}

void AudioEchoEffect::SetDelay(float delay)
{
	m_delay = CheckRange(delay, 0.001f, maxDelay, "Echo delay has to be in range from 0.001 to 2 seconds");
}

void AudioEchoEffect::SetFeedback(float feedback)
{
	m_feedback = CheckRange(feedback, 0.0f, 0.99f, "Echo feedback has to be in range from 0 to 0.99");
}

void AudioEchoEffect::SetMix(float mix)
{
	m_mix = CheckMix(mix);
}

float AudioEchoEffect::GetDelay() const
{
	return m_delay;
}

float AudioEchoEffect::GetFeedback() const
{
	return m_feedback;
}

float AudioEchoEffect::GetMix() const
{
	return m_mix;
}

AudioReverbEffect::AudioReverbEffect(float decayTime, float damping, float mix)
	:
	AudioEffect(AudioEffectType::Reverb)
{
	SetDecayTime(decayTime);
	SetDamping(damping);
	SetMix(mix);
}

void AudioReverbEffect::SetDecayTime(float decayTime)
{
	m_decayTime = CheckRange(decayTime, 0.05f, 30.0f, "Reverb decay time has to be in range from 0.05 to 30 seconds");
}

void AudioReverbEffect::SetDamping(float damping)
{
	m_damping = CheckRange(damping, 0.0f, 1.0f, "Reverb damping has to be in range from 0 to 1");
}

void AudioReverbEffect::SetMix(float mix)
{
	m_mix = CheckMix(mix);
}

float AudioReverbEffect::GetDecayTime() const
{
	return m_decayTime;
}

float AudioReverbEffect::GetDamping() const
{
	return m_damping;
}

float AudioReverbEffect::GetMix() const
{
	return m_mix;
}

AudioCompressorEffect::AudioCompressorEffect(float threshold, float ratio, float attack, float release, float makeupGain)
	:
	AudioEffect(AudioEffectType::Compressor)
{
	SetThreshold(threshold);
	SetRatio(ratio);
	SetAttack(attack);
	SetRelease(release);
	SetMakeupGain(makeupGain);
}

void AudioCompressorEffect::SetThreshold(float threshold)
{
	m_threshold = CheckRange(threshold, -100.0f, 24.0f, "Compressor threshold has to be in range from -100 to 24 dB");
}

void AudioCompressorEffect::SetRatio(float ratio)
{
	m_ratio = CheckRange(ratio, 1.0f, 1000.0f, "Compressor ratio has to be in range from 1 to 1000");
}

void AudioCompressorEffect::SetAttack(float attack)
{
	m_attack = CheckRange(attack, 0.0f, 10.0f, "Compressor attack has to be in range from 0 to 10 seconds");
}

void AudioCompressorEffect::SetRelease(float release)
{
	m_release = CheckRange(release, 0.0f, 10.0f, "Compressor release has to be in range from 0 to 10 seconds");
}

void AudioCompressorEffect::SetMakeupGain(float makeupGain)
{
	m_makeupGain = CheckRange(makeupGain, -48.0f, 48.0f, "Compressor makeup gain has to be in range from -48 to 48 dB");
}

float AudioCompressorEffect::GetThreshold() const
{
	return m_threshold;
}

float AudioCompressorEffect::GetRatio() const
{
	return m_ratio;
}

float AudioCompressorEffect::GetAttack() const
{
	return m_attack;
}

float AudioCompressorEffect::GetRelease() const
{
	return m_release;
}

float AudioCompressorEffect::GetMakeupGain() const
{
	return m_makeupGain;
}

AudioDistortionEffect::AudioDistortionEffect(float drive, float mix)
	:
	AudioEffect(AudioEffectType::Distortion)
{
	SetDrive(drive);
	SetMix(mix);
}

void AudioDistortionEffect::SetDrive(float drive)
{
	m_drive = CheckRange(drive, 0.01f, 100.0f, "Distortion drive has to be in range from 0.01 to 100");
}

void AudioDistortionEffect::SetMix(float mix)
{
	m_mix = CheckMix(mix);
}

float AudioDistortionEffect::GetDrive() const
{
	return m_drive;
}

float AudioDistortionEffect::GetMix() const
{
	return m_mix;
}
