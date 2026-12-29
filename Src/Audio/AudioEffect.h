#pragma once
#include "Includes/CppIncludes.h"
#include <atomic>

enum class AudioEffectType
{
	LowPass,
	HighPass,
	Echo,
	Reverb,
	Compressor,
	Distortion
};

// parameters of an effect, every setter is safe to call while it plays
class AudioEffect
{
public:
	AudioEffect(const AudioEffect&) = delete;
	AudioEffect& operator=(const AudioEffect&) = delete;
	virtual ~AudioEffect() = default;

public:
	AudioEffectType GetType() const;
	void SetEnabled(bool enabled);
	bool IsEnabled() const;

public: // used by the chain which holds the effect
	void Attach(); // throws if the effect is already in a chain
	void Detach();

protected:
	AudioEffect(AudioEffectType type);

private:
	const AudioEffectType m_type;
	std::atomic<bool> m_isEnabled = true;
	bool m_isAttached = false;
};

class AudioLowPassEffect : public AudioEffect
{
public:
	AudioLowPassEffect(float cutoff); // in Hz

public:
	void SetCutoff(float cutoff);
	float GetCutoff() const;

private:
	std::atomic<float> m_cutoff = 0.0f;
};

class AudioHighPassEffect : public AudioEffect
{
public:
	AudioHighPassEffect(float cutoff); // in Hz

public:
	void SetCutoff(float cutoff);
	float GetCutoff() const;

private:
	std::atomic<float> m_cutoff = 0.0f;
};

class AudioEchoEffect : public AudioEffect
{
public:
	static constexpr float maxDelay = 2.0f;

public:
	AudioEchoEffect(float delay, float feedback, float mix);

public:
	void SetDelay(float delay); // in seconds, up to maxDelay
	void SetFeedback(float feedback); // from 0 to below 1
	void SetMix(float mix); // 0 is dry, 1 is only the echo

	float GetDelay() const;
	float GetFeedback() const;
	float GetMix() const;

private:
	std::atomic<float> m_delay = 0.0f;
	std::atomic<float> m_feedback = 0.0f;
	std::atomic<float> m_mix = 0.0f;
};

// designed reverb, needs no geometry
class AudioReverbEffect : public AudioEffect
{
public:
	AudioReverbEffect(float decayTime, float damping, float mix);

public:
	void SetDecayTime(float decayTime); // seconds to fall by 60 dB
	void SetDamping(float damping); // 0 to 1, how much faster high frequencies fade
	void SetMix(float mix);

	float GetDecayTime() const;
	float GetDamping() const;
	float GetMix() const;

private:
	std::atomic<float> m_decayTime = 0.0f;
	std::atomic<float> m_damping = 0.0f;
	std::atomic<float> m_mix = 0.0f;
};

class AudioCompressorEffect : public AudioEffect
{
public:
	AudioCompressorEffect(float threshold, float ratio, float attack, float release, float makeupGain);

public:
	void SetThreshold(float threshold); // dB
	void SetRatio(float ratio); // 1 or more
	void SetAttack(float attack); // seconds
	void SetRelease(float release); // seconds
	void SetMakeupGain(float makeupGain); // dB

	float GetThreshold() const;
	float GetRatio() const;
	float GetAttack() const;
	float GetRelease() const;
	float GetMakeupGain() const;

private:
	std::atomic<float> m_threshold = 0.0f;
	std::atomic<float> m_ratio = 1.0f;
	std::atomic<float> m_attack = 0.0f;
	std::atomic<float> m_release = 0.0f;
	std::atomic<float> m_makeupGain = 0.0f;
};

class AudioDistortionEffect : public AudioEffect
{
public:
	AudioDistortionEffect(float drive, float mix);

public:
	void SetDrive(float drive); // above 0, larger is harsher
	void SetMix(float mix);

	float GetDrive() const;
	float GetMix() const;

private:
	std::atomic<float> m_drive = 1.0f;
	std::atomic<float> m_mix = 0.0f;
};
