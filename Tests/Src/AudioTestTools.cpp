#include "AudioTestTools.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace
{
	constexpr float twoPi = 6.28318530717958647f;

	size_t ToFrame(const AudioTestTools::Samples& samples, float time)
	{
		const float frame = std::max(time, 0.0f) * static_cast<float>(AudioTestTools::sampleRate);

		return std::min(static_cast<size_t>(frame), samples.size() / 2);
	}

	// Goertzel algorithm, works for any frequency
	float Power(const AudioTestTools::Samples& samples, unsigned int channel, float frequency, size_t first, size_t last)
	{
		const double omega = static_cast<double>(twoPi) * frequency / AudioTestTools::sampleRate;
		const double coefficient = 2.0 * std::cos(omega);

		double previous = 0.0;
		double beforePrevious = 0.0;

		for (size_t frame = first; frame < last; frame++)
		{
			const double current = samples[frame * 2 + channel] + coefficient * previous - beforePrevious;

			beforePrevious = previous;
			previous = current;
		}

		return static_cast<float>(previous * previous + beforePrevious * beforePrevious - coefficient * previous * beforePrevious);
	}
}

std::string AudioTestTools::GetAssetPath(const std::string& path)
{
	// source files are read from the source tree, two folders above Build/<configuration>
	return "../../Assets/" + path;
}

AudioSystemOptions AudioTestTools::GetOptions()
{
	AudioSystemOptions options;
	options.SetOffline(true);
	options.SetSampleRate(sampleRate);
	options.SetFrameSize(frameSize);
	options.SetReflectionRayCount(1024);
	options.SetReflectionBounceCount(8);
	options.SetReflectionDuration(1.0f);

	return options;
}

std::unique_ptr<AudioSystem> AudioTestTools::CreateSystem()
{
	return AudioSystem::Create(GetOptions());
}

std::vector<float> AudioTestTools::MakeTone(float frequency, float amplitude, float duration, unsigned int rate)
{
	std::vector<float> samples(static_cast<size_t>(std::lround(duration * static_cast<float>(rate))));

	for (size_t i = 0; i < samples.size(); i++)
		samples[i] = amplitude * static_cast<float>(std::sin(static_cast<double>(twoPi) * frequency * static_cast<double>(i) / rate));

	return samples;
}

std::vector<float> AudioTestTools::MakeNoise(float amplitude, float duration, unsigned int seed)
{
	std::vector<float> samples(static_cast<size_t>(std::lround(duration * static_cast<float>(sampleRate))));

	// the distributions of the standard library differ between versions, the engine of the generator does not
	std::mt19937 generator(seed);

	for (float& sample : samples)
		sample = amplitude * (static_cast<float>(generator() % 65536) / 32767.5f - 1.0f);

	return samples;
}

std::vector<float> AudioTestTools::MakeBurst(float amplitude, float silence, float duration)
{
	std::vector<float> samples(static_cast<size_t>(std::lround(silence * static_cast<float>(sampleRate))), 0.0f);
	const std::vector<float> noise = MakeNoise(amplitude, duration);

	samples.insert(samples.end(), noise.begin(), noise.end());

	return samples;
}

std::shared_ptr<AudioClip> AudioTestTools::MakeClip(AudioSystem& audio, const std::vector<float>& samples, unsigned int channelCount)
{
	return audio.CreateClip(samples, channelCount, sampleRate);
}

AudioSourceDescription AudioTestTools::PlainSpatial()
{
	AudioSourceDescription description;
	description.hasOcclusion = false;
	description.hasTransmission = false;
	description.hasAirAbsorption = false;
	description.hasPaths = false;
	description.hasReflections = false;

	return description;
}

AudioSourceDescription AudioTestTools::NonSpatial()
{
	AudioSourceDescription description;
	description.isSpatial = false;

	return description;
}

AudioPose AudioTestTools::MakePose(float x, float y, float z, float yaw)
{
	AudioPose pose;
	pose.position = { x, y, z };
	DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, yaw, 0.0f));

	return pose;
}

AudioMeshDescription AudioTestTools::MakeBox(DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT3 position, const AudioMaterial& material, bool isMovable)
{
	AudioMeshDescription mesh;
	mesh.material = material;
	mesh.pose.position = position;
	mesh.isMovable = isMovable;

	for (unsigned int corner = 0; corner < 8; corner++)
		mesh.vertices.push_back({
			(corner & 1) != 0 ? halfExtents.x : -halfExtents.x,
			(corner & 2) != 0 ? halfExtents.y : -halfExtents.y,
			(corner & 4) != 0 ? halfExtents.z : -halfExtents.z });

	// front faces are clockwise when seen from outside
	mesh.indices = {
		0, 2, 3, 0, 3, 1, // -z
		5, 7, 6, 5, 6, 4, // +z
		4, 6, 2, 4, 2, 0, // -x
		1, 3, 7, 1, 7, 5, // +x
		2, 6, 7, 2, 7, 3, // +y
		4, 0, 1, 4, 1, 5 // -y
	};

	return mesh;
}

std::vector<std::unique_ptr<AudioGeometry>> AudioTestTools::MakeRoom(AudioSystem& audio, const AudioMaterial& material)
{
	std::vector<std::unique_ptr<AudioGeometry>> room;

	const auto add = [&](DirectX::XMFLOAT3 halfExtents, DirectX::XMFLOAT3 position)
		{
			room.push_back(audio.CreateGeometry(MakeBox(halfExtents, position, material)));
		};

	add({ 4.5f, 0.25f, 5.5f }, { 0.0f, -2.25f, 2.0f }); // floor
	add({ 4.5f, 0.25f, 5.5f }, { 0.0f, 2.25f, 2.0f }); // ceiling
	add({ 0.25f, 2.0f, 5.0f }, { -4.25f, 0.0f, 2.0f });
	add({ 0.25f, 2.0f, 5.0f }, { 4.25f, 0.0f, 2.0f });
	add({ 4.5f, 2.0f, 0.25f }, { 0.0f, 0.0f, -3.25f });
	add({ 4.5f, 2.0f, 0.25f }, { 0.0f, 0.0f, 7.25f });

	return room;
}

AudioTestTools::Samples AudioTestTools::Render(AudioSystem& audio, float seconds, const std::function<void(float)>& beforeUpdate)
{
	const size_t blockCount = static_cast<size_t>(std::ceil(seconds / blockTime));

	Samples samples(blockCount * frameSize * 2, 0.0f);

	for (size_t block = 0; block < blockCount; block++)
	{
		if (beforeUpdate)
			beforeUpdate(static_cast<float>(block) * blockTime);

		audio.Update(blockTime);
		audio.Render(std::span<float>(samples).subspan(block * frameSize * 2, frameSize * 2));
	}

	return samples;
}

void AudioTestTools::Append(Samples& target, const Samples& samples)
{
	target.insert(target.end(), samples.begin(), samples.end());
}

float AudioTestTools::Rms(const Samples& samples, unsigned int channel, float start, float end)
{
	const size_t first = ToFrame(samples, start);
	const size_t last = ToFrame(samples, end);

	REQUIRE(last > first);

	double sum = 0.0;

	for (size_t frame = first; frame < last; frame++)
	{
		const double sample = samples[frame * 2 + channel];
		sum += sample * sample;
	}

	return static_cast<float>(std::sqrt(sum / static_cast<double>(last - first)));
}

float AudioTestTools::Rms(const Samples& samples, float start, float end)
{
	const float leftRms = Rms(samples, left, start, end);
	const float rightRms = Rms(samples, right, start, end);

	return std::sqrt((leftRms * leftRms + rightRms * rightRms) * 0.5f);
}

float AudioTestTools::Peak(const Samples& samples)
{
	float peak = 0.0f;

	for (const float sample : samples)
		peak = std::max(peak, std::fabs(sample));

	return peak;
}

float AudioTestTools::Amplitude(const Samples& samples, unsigned int channel, float frequency, float start, float end)
{
	const size_t first = ToFrame(samples, start);
	const size_t last = ToFrame(samples, end);

	REQUIRE(last > first);

	return 2.0f * std::sqrt(std::max(Power(samples, channel, frequency, first, last), 0.0f)) / static_cast<float>(last - first);
}

float AudioTestTools::PeakFrequency(const Samples& samples, unsigned int channel, float minimum, float maximum, float start, float end)
{
	float bestFrequency = minimum;
	float bestAmplitude = 0.0f;

	for (float frequency = minimum; frequency <= maximum; frequency += 1.0f)
	{
		const float amplitude = Amplitude(samples, channel, frequency, start, end);

		if (amplitude > bestAmplitude)
		{
			bestAmplitude = amplitude;
			bestFrequency = frequency;
		}
	}

	return bestFrequency;
}

float AudioTestTools::BiggestStep(const Samples& samples)
{
	float step = 0.0f;

	for (size_t i = 2; i < samples.size(); i++)
		step = std::max(step, std::fabs(samples[i] - samples[i - 2]));

	return step;
}

AudioTestTools::Samples AudioTestTools::Subtract(const Samples& first, const Samples& second)
{
	REQUIRE(first.size() == second.size());

	Samples result(first.size());

	for (size_t i = 0; i < first.size(); i++)
		result[i] = first[i] - second[i];

	return result;
}

float AudioTestTools::MaxDifference(const Samples& first, const Samples& second)
{
	return Peak(Subtract(first, second));
}

float AudioTestTools::SpectralDifference(const Samples& first, const Samples& second)
{
	constexpr unsigned int bandCount = 20;
	constexpr unsigned int frequenciesInBand = 8;

	const auto bandPower = [](const Samples& samples, unsigned int band)
		{
			float sum = 0.0f;

			for (unsigned int i = 0; i < frequenciesInBand; i++)
			{
				// 5 octaves from 500 Hz, spaced logarithmically
				const float position = (static_cast<float>(band) + static_cast<float>(i) / frequenciesInBand) / bandCount;
				const float frequency = 500.0f * std::pow(32.0f, position);

				sum += Power(samples, left, frequency, 0, samples.size() / 2);
				sum += Power(samples, right, frequency, 0, samples.size() / 2);
			}

			return std::max(sum, 1.0e-20f);
		};

	float difference = 0.0f;

	for (unsigned int band = 0; band < bandCount; band++)
		difference += std::fabs(10.0f * std::log10(bandPower(first, band) / bandPower(second, band)));

	return difference / bandCount;
}
