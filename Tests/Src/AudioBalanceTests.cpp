// how loud reflections are against the direct sound, in the room of the audio sample with the default options
#include "AudioTestTools.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <sstream>

using namespace AudioTestTools;

namespace
{
	struct Position
	{
		const char* name;
		DirectX::XMFLOAT3 source;
		DirectX::XMFLOAT3 listener;
		float yaw;
		float minDistance;
		float maxDistance;
	};

	const DirectX::XMFLOAT3 roomSound = { -2.2f, 1.2f, 21.8f };

	// the first three are used by the checks
	const Position positions[] =
	{
		{ "room: inside, source on the left", roomSound, { 0.0f, 1.7f, 20.0f }, -0.88f + 1.5708f, 1.0f, 30.0f },
		{ "room: in the doorway", roomSound, { 0.0f, 1.7f, 17.1f }, 0.0f, 1.0f, 30.0f },
		{ "room: 4 m before the door", roomSound, { 0.0f, 1.7f, 13.0f }, 0.0f, 1.0f, 30.0f },
		{ "tunnel: before the entrance", { 14.0f, 1.5f, 18.0f }, { 14.0f, 1.7f, -7.0f }, 0.0f, 2.0f, 45.0f },
		{ "open: 4 m to the right", { 4.0f, 2.0f, 0.0f }, { 0.0f, 1.7f, 0.0f }, 0.0f, 1.0f, 40.0f }
	};

	// ground, room and tunnel of the sample
	std::vector<std::unique_ptr<AudioGeometry>> MakeSampleWorld(AudioSystem& audio)
	{
		std::vector<std::unique_ptr<AudioGeometry>> world;

		const auto add = [&](DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, const AudioMaterial& material)
			{
				world.push_back(audio.CreateGeometry(MakeBox({ size.x * 0.5f, size.y * 0.5f, size.z * 0.5f }, position, material)));
			};

		add({ 50.0f, 1.0f, 60.0f }, { 0.0f, -0.5f, 10.0f }, AudioMaterial::Generic());

		const AudioMaterial wood = AudioMaterial::Wood();

		add({ 7.0f, 0.05f, 6.0f }, { 0.0f, 0.025f, 20.0f }, wood);
		add({ 0.2f, 3.2f, 6.0f }, { -3.4f, 1.6f, 20.0f }, wood);
		add({ 0.2f, 3.2f, 6.0f }, { 3.4f, 1.6f, 20.0f }, wood);
		add({ 6.6f, 3.2f, 0.2f }, { 0.0f, 1.6f, 22.9f }, wood);
		add({ 2.6f, 3.2f, 0.2f }, { -2.0f, 1.6f, 17.1f }, wood);
		add({ 2.6f, 3.2f, 0.2f }, { 2.0f, 1.6f, 17.1f }, wood);
		add({ 1.4f, 0.8f, 0.2f }, { 0.0f, 2.8f, 17.1f }, wood);
		add({ 7.0f, 0.2f, 6.0f }, { 0.0f, 3.3f, 20.0f }, wood);

		const AudioMaterial concrete = AudioMaterial::Concrete();

		add({ 4.0f, 0.1f, 30.0f }, { 14.0f, 0.05f, 11.0f }, concrete);
		add({ 0.5f, 3.6f, 30.0f }, { 11.75f, 1.8f, 11.0f }, concrete);
		add({ 0.5f, 3.6f, 30.0f }, { 16.25f, 1.8f, 11.0f }, concrete);
		add({ 5.0f, 0.5f, 30.0f }, { 14.0f, 3.85f, 11.0f }, concrete);

		return world;
	}

	// the default reflections where the level itself is checked. Cheap ones are much faster in Debug, and enough
	// to see whether something blocks them
	AudioSystemOptions MakeOptions(AudioOutputMode mode, bool isCheap)
	{
		AudioSystemOptions options;

		if (isCheap)
		{
			options = GetOptions();
			options.SetReflectionRayCount(512);
		}

		options.SetOffline(true);
		options.SetOutputMode(mode);

		return options;
	}

	// noise from one source, after its reflections have built up
	Samples RenderPosition(const Position& position, AudioOutputMode mode, float reflectionsVolume, bool isCheap)
	{
		const AudioSystemOptions options = MakeOptions(mode, isCheap);

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
		audio->SetReflectionsVolume(reflectionsVolume);

		const std::vector<std::unique_ptr<AudioGeometry>> world = MakeSampleWorld(*audio);

		AudioSourceDescription description;
		description.isLooping = true;
		description.minDistance = position.minDistance;
		description.maxDistance = position.maxDistance;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.1f, 2.0f)), description,
			MakePose(position.source.x, position.source.y, position.source.z));

		audio->SetListener(MakePose(position.listener.x, position.listener.y, position.listener.z, position.yaw));
		source->Play();

		const Samples samples = Render(*audio, 2.2f);

		return Samples(samples.begin() + static_cast<size_t>(1.7f * sampleRate) * 2, samples.end());
	}

	float Decibels(float value)
	{
		return 20.0f * std::log10(value + 1.0e-9f);
	}

	float Level(const Samples& samples)
	{
		return Decibels(Rms(samples));
	}

	// right ear against the left one, negative for a source on the left
	float Difference(const Samples& samples)
	{
		return Decibels(Rms(samples, right)) - Decibels(Rms(samples, left));
	}

	struct Measurement
	{
		float dry;
		float total;
		float reflections;
		float dryDifference;
		float totalDifference;
	};

	Measurement Measure(const Position& position, AudioOutputMode mode, float reflectionsVolume, bool isCheap = false)
	{
		const Samples dry = RenderPosition(position, mode, 0.0f, isCheap);
		const Samples total = RenderPosition(position, mode, reflectionsVolume, isCheap);

		return { Level(dry), Level(total), Level(Subtract(total, dry)), Difference(dry), Difference(total) };
	}

	Samples Part(const Samples& samples, float start, float end)
	{
		return Samples(samples.begin() + static_cast<size_t>(start * sampleRate) * 2, samples.begin() + static_cast<size_t>(end * sampleRate) * 2);
	}

	// the listener behind a wall which lets nothing through
	Samples RenderBehindWall(AudioOutputMode mode, float reflectionsVolume, bool hasOcclusion)
	{
		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(MakeOptions(mode, true));
		audio->SetReflectionsVolume(reflectionsVolume);

		const std::vector<std::unique_ptr<AudioGeometry>> world = MakeSampleWorld(*audio);

		AudioMaterial material = AudioMaterial::Concrete();
		material.transmission = { 0.0f, 0.0f, 0.0f };
		// reflections find their way around its ends
		const std::unique_ptr<AudioGeometry> wall = audio->CreateGeometry(MakeBox({ 0.1f, 1.7f, 1.2f }, { 0.0f, 1.65f, 20.7f }, material));

		AudioSourceDescription description;
		description.isLooping = true;
		description.hasOcclusion = hasOcclusion;
		description.hasPaths = false; // isolate direct occlusion without paths around the partial wall

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.1f, 2.0f)), description, MakePose(roomSound.x, roomSound.y, roomSound.z));

		audio->SetListener(MakePose(1.5f, 1.7f, 20.0f));
		source->Play();

		return Part(Render(*audio, 2.2f), 1.7f, 2.2f);
	}

	// 1 s in the room, 0.5 s walking out to 4 m before the door, 0.75 s there, 0.5 s walking back, 0.75 s inside
	Samples RenderWalk(AudioOutputMode mode, float reflectionsVolume, bool isTone, bool hasOcclusion = true)
	{
		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(MakeOptions(mode, true));
		audio->SetReflectionsVolume(reflectionsVolume);

		const std::vector<std::unique_ptr<AudioGeometry>> world = MakeSampleWorld(*audio);

		AudioSourceDescription description;
		description.isLooping = true;
		description.hasOcclusion = hasOcclusion;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, isTone ? MakeTone(200.0f, 0.3f, 1.0f) : MakeNoise(0.1f, 1.0f)), description,
			MakePose(roomSound.x, roomSound.y, roomSound.z));

		audio->SetListener(MakePose(0.0f, 1.7f, 20.0f));
		source->Play();

		return Render(*audio, 3.5f, [&](float time)
			{
				const float out = std::clamp((time - 1.0f) * 2.0f, 0.0f, 1.0f) - std::clamp((time - 2.25f) * 2.0f, 0.0f, 1.0f);

				audio->SetListener(MakePose(0.0f, 1.7f, 20.0f - 7.0f * out));
			});
	}
}

// apart from the other audio tests, so they run at the same time
TEST_SUITE("AudioBalance")
{
	TEST_CASE("The default reflections leave the direct sound to give the direction and the distance")
	{
		const float volume = AudioSystemOptions{}.GetReflectionsVolume();
		float ratios[2][std::size(positions)];

		for (const AudioOutputMode mode : { AudioOutputMode::Headphones, AudioOutputMode::Speakers })
		{
			const bool isSpeakers = mode == AudioOutputMode::Speakers;
			CAPTURE(isSpeakers);

			std::vector<Measurement> measurements;
			std::ostringstream table;
			table.precision(1);
			table << std::fixed << (isSpeakers ? "speakers" : "headphones") << ": dry, total, reflections (dB), right minus left dry, total";

			for (size_t i = 0; i < std::size(positions); i++)
			{
				const Measurement measured = Measure(positions[i], mode, volume);
				measurements.push_back(measured);
				ratios[isSpeakers][i] = measured.reflections - measured.dry;

				table << "\n  " << positions[i].name << ": " << measured.dry << ", " << measured.total << ", " << measured.reflections
					<< ", " << measured.dryDifference << ", " << measured.totalDifference;
			}

			MESSAGE(table.str());

			const Measurement& inside = measurements[0];
			const Measurement& outside = measurements[2];

			// the source is on the left
			CHECK(inside.totalDifference <= -6.0f);
			CHECK(inside.total - outside.total >= 12.0f); // sound also leaves through the open doorway

			// the doorway is quieter almost as much as the direct sound alone gets
			const Measurement& doorway = measurements[1];
			CHECK(inside.total - doorway.total >= inside.dry - doorway.dry - 2.5f);

			// the room is still heard
			CHECK(inside.reflections >= inside.dry - 10.0f);
		}

		// both modes have the same balance, where the room decides it
		CHECK(std::fabs(ratios[0][0] - ratios[1][0]) <= 2.0f);
		CHECK(std::fabs(ratios[0][1] - ratios[1][1]) <= 2.0f);
	}

	TEST_CASE("Reflections of a blocked sound can't be heard either")
	{
		for (const AudioOutputMode mode : { AudioOutputMode::Headphones, AudioOutputMode::Speakers })
		{
			CAPTURE(static_cast<int>(mode));

			const float volume = AudioSystemOptions{}.GetReflectionsVolume();

			// through the front wall of wood
			const float inside = Measure(positions[0], mode, volume, true).reflections;
			CHECK(Measure(positions[2], mode, volume, true).reflections <= inside - 20.0f);

			// behind a wall which lets nothing through, across the whole room
			for (const bool hasOcclusion : { true, false })
			{
				CAPTURE(hasOcclusion);

				const Samples reflections = Subtract(RenderBehindWall(mode, volume, hasOcclusion), RenderBehindWall(mode, 0.0f, hasOcclusion));

				if (hasOcclusion)
					CHECK(Level(reflections) < -80.0f);
				else
					CHECK(Level(reflections) > inside - 10.0f);
			}
		}
	}

	TEST_CASE("Walking out of the room takes the reflections away, walking back brings them")
	{
		for (const AudioOutputMode mode : { AudioOutputMode::Headphones, AudioOutputMode::Speakers })
		{
			CAPTURE(static_cast<int>(mode));

			const float volume = AudioSystemOptions{}.GetReflectionsVolume();
			const Samples reflections = Subtract(RenderWalk(mode, volume, false), RenderWalk(mode, 0.0f, false));

			const float before = Level(Part(reflections, 0.6f, 1.0f));

			// the walk out ends at 1.5 s, the walk back starts at 2.25 s
			CHECK(Level(Part(reflections, 1.8f, 2.2f)) <= before - 20.0f);
			CHECK(Level(Part(reflections, 1.5f, 2.0f)) <= before - 15.0f);

			// each simulation casts other rays, which alone changes the level by up to 3 dB. the same walk with a
			// source which nothing can block runs the same simulations
			const Samples unblocked = Subtract(RenderWalk(mode, volume, false, false), RenderWalk(mode, 0.0f, false, false));
			const auto gating = [&](float start, float end) { return Level(Part(reflections, start, end)) - Level(Part(unblocked, start, end)); };

			CHECK(std::fabs(gating(0.6f, 1.0f)) < 1.0f);
			CHECK(std::fabs(gating(3.0f, 3.25f)) < 1.0f);
			CHECK(std::fabs(gating(3.25f, 3.5f)) < 1.0f);

			// a tone shows clicks, which noise would hide
			const Samples tone = RenderWalk(mode, volume, true);
			const float steady = BiggestStep(Part(tone, 0.6f, 1.0f));

			CAPTURE(steady);
			CHECK(BiggestStep(Part(tone, 0.6f, 3.5f)) <= steady * 1.5f);
		}
	}
}
