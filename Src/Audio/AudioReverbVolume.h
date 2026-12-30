#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/AudioTypes.h"

struct AudioReverbVolumeDescription
{
	DirectX::XMFLOAT3 halfExtents{ 5.0f, 5.0f, 5.0f };
	AudioPose pose{};
	float decayTime = 1.5f; // seconds to fall by 60 dB
	float damping = 0.5f; // 0 to 1
	float wetMix = 0.5f; // 0 to 1
	float fadeDistance = 1.0f; // metres outside box over which weight fades 1 -> 0
	float reflectionsScale = 0.0f; // 0 replaces geometric reflections, 1 keeps full geometric reflections
	int priority = 0; // higher wins when overlapping
	bool isEnabled = true;
};

// oriented box region that overrides reverb parameters when the listener enters it
class AudioReverbVolume
{
public:
	AudioReverbVolume() = default;
	AudioReverbVolume(const AudioReverbVolume&) = delete;
	AudioReverbVolume& operator=(const AudioReverbVolume&) = delete;
	virtual ~AudioReverbVolume() = default;

public:
	virtual void SetPose(const AudioPose& pose) = 0;
	virtual AudioPose GetPose() const = 0;

	virtual void SetHalfExtents(const DirectX::XMFLOAT3& halfExtents) = 0;
	virtual DirectX::XMFLOAT3 GetHalfExtents() const = 0;

	virtual void SetDecayTime(float decayTime) = 0;
	virtual float GetDecayTime() const = 0;

	virtual void SetDamping(float damping) = 0;
	virtual float GetDamping() const = 0;

	virtual void SetWetMix(float wetMix) = 0;
	virtual float GetWetMix() const = 0;

	virtual void SetFadeDistance(float fadeDistance) = 0;
	virtual float GetFadeDistance() const = 0;

	virtual void SetReflectionsScale(float reflectionsScale) = 0;
	virtual float GetReflectionsScale() const = 0;

	virtual void SetPriority(int priority) = 0;
	virtual int GetPriority() const = 0;

	virtual void SetEnabled(bool isEnabled) = 0;
	virtual bool IsEnabled() const = 0;
};
