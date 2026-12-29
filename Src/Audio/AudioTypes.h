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
