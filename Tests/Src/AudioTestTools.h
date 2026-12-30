#pragma once
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"

// shared by all tests which listen to what was rendered
namespace AudioTestTools
{
	constexpr unsigned int sampleRate = 48000;
	constexpr unsigned int frameSize = 512;
	constexpr float blockTime = static_cast<float>(frameSize) / static_cast<float>(sampleRate);

	// interleaved stereo
	using Samples = std::vector<float>;

	constexpr unsigned int left = 0;
	constexpr unsigned int right = 1;

	// path of a file in Assets/, Debug reads them from the source tree
	std::string GetAssetPath(const std::string& path);

	// offline, with cheap reflections so the tests stay fast
	AudioSystemOptions GetOptions();
	std::unique_ptr<AudioSystem> CreateSystem();

	// mono samples at the sample rate, unless a rate is given
	std::vector<float> MakeTone(float frequency, float amplitude, float duration, unsigned int rate = sampleRate);
	std::vector<float> MakeNoise(float amplitude, float duration, unsigned int seed = 1);

	// short noise burst which starts after the given silence, long enough to measure what comes after it
	std::vector<float> MakeBurst(float amplitude, float silence, float duration);

	std::shared_ptr<AudioClip> MakeClip(AudioSystem& audio, const std::vector<float>& samples, unsigned int channelCount = 1);

	// description of a source which is only affected by distance and direction
	AudioSourceDescription PlainSpatial();
	AudioSourceDescription NonSpatial();

	AudioPose MakePose(float x, float y, float z, float yaw = 0.0f);

	// box shaped wall
	AudioMeshDescription MakeBox(DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT3 position, const AudioMaterial& material, bool isMovable = false);

	// closed room around the origin, x from -4 to 4, y from -2 to 2, z from -3 to 7
	std::vector<std::unique_ptr<AudioGeometry>> MakeRoom(AudioSystem& audio, const AudioMaterial& material);

	// renders whole blocks, updating the system before each one. The callback gets the time of the block
	Samples Render(AudioSystem& audio, float seconds, const std::function<void(float)>& beforeUpdate = {});
	void Append(Samples& target, const Samples& samples);

	// times are in seconds from the start of the samples
	float Rms(const Samples& samples, unsigned int channel, float start = 0.0f, float end = 1000.0f);
	float Rms(const Samples& samples, float start = 0.0f, float end = 1000.0f); // both channels
	float Peak(const Samples& samples);

	// amplitude of one frequency
	float Amplitude(const Samples& samples, unsigned int channel, float frequency, float start = 0.0f, float end = 1000.0f);

	// strongest frequency in the range, searched in steps of 1 Hz
	float PeakFrequency(const Samples& samples, unsigned int channel, float minimum, float maximum, float start, float end);

	// biggest difference between neighbouring frames, a click makes it large
	float BiggestStep(const Samples& samples);

	// first minus second, both have to be of the same length
	Samples Subtract(const Samples& first, const Samples& second);
	float MaxDifference(const Samples& first, const Samples& second);

	// mean difference in decibels between the spectra of two sounds, over bands from 500 Hz to 16 kHz
	float SpectralDifference(const Samples& first, const Samples& second);
}
