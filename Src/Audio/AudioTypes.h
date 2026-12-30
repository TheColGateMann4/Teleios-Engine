#pragma once
#include "Includes/CppIncludes.h"
#include <DirectXMath.h>

enum class AudioOutputMode
{
	Headphones,
	Speakers
};

enum class AudioLoadMode
{
	Decode, // whole file is kept in memory
	Stream // read while playing, for music
};

enum class AudioBusPreset
{
	None,
	Underwater,
	Deafened
};

struct AudioDuckingDescription
{
	float threshold = -24.0f; // dB on the trigger bus above which ducking activates
	float reduction = 12.0f; // dB of attenuation, zero or positive
	float attack = 0.02f; // seconds to duck down
	float release = 0.25f; // seconds to recover
	float hold = 0.0f; // seconds to stay ducked after the trigger falls below threshold
};

// same coordinates as the scene: left-handed, +Y up, +Z forward, units are metres
struct AudioPose
{
	DirectX::XMFLOAT3 position{};
	DirectX::XMFLOAT4 rotation{ 0.0f, 0.0f, 0.0f, 1.0f };
};

// low, middle and high frequencies, every value from 0 to 1
struct AudioMaterial
{
	DirectX::XMFLOAT3 absorption{ 0.10f, 0.20f, 0.30f };
	float scattering = 0.05f;
	DirectX::XMFLOAT3 transmission{ 0.100f, 0.050f, 0.030f };

	static AudioMaterial Generic();
	static AudioMaterial Concrete();
	static AudioMaterial Brick();
	static AudioMaterial Wood();
	static AudioMaterial Metal();
	static AudioMaterial Glass();
	static AudioMaterial Carpet();
	static AudioMaterial Rock();
};

struct AudioDebugStats
{
	bool hasDevice = false;
	AudioOutputMode outputMode = AudioOutputMode::Headphones;
	unsigned int playingSourceCount = 0;
	unsigned int activeVoiceCount = 0;
	unsigned int virtualizedVoiceCount = 0;
	unsigned int maxActiveVoices = 0;
	unsigned int reflectingSourceCount = 0;
	unsigned int maxReflectingSources = 0;
	unsigned int geometryCount = 0;
	unsigned int reverbVolumeCount = 0;
	float reverbOverrideWeight = 0.0f;
	float audioThreadMs = 0.0f;
	float audioThreadPeakMs = 0.0f;
	float audioThreadLoad = 0.0f;
	float simulationMs = 0.0f;
	float pathfinderMs = 0.0f;
};

struct AudioDebugSourceInfo
{
	DirectX::XMFLOAT3 position{};
	float distance = 0.0f;
	float volume = 1.0f;
	float occlusion = 1.0f;
	float pathLevel = 0.0f;
	int priority = 0;
	bool isSpatial = true;
	bool isPlaying = false;
	bool isVirtualized = false;
	bool isReflecting = false;
	bool isUsingCheapSpatial = false;
	std::string busName;
	std::vector<std::vector<DirectX::XMFLOAT3>> paths;
};
