// geometry: occlusion, transmission, reflections and their cost
#include "AudioTestTools.h"

#include "Audio/SteamAudio/SteamAudioSource.h"
#include "Audio/SteamAudio/SteamAudioSystem.h"

#include <doctest/doctest.h>

#include <chrono>
#include <thread>

using namespace AudioTestTools;

namespace
{
	// one looping tone from 4 metres ahead, without reflections
	struct OcclusionScene
	{
		OcclusionScene(float frequency = 440.0f)
			:
			frequency(frequency),
			audio(CreateSystem())
		{
			AudioSourceDescription description;
			description.isLooping = true;
			description.hasReflections = false;
			description.hasAirAbsorption = false;

			source = audio->CreateSource(MakeClip(*audio, MakeTone(frequency, 0.8f, 1.0f)), description, MakePose(0.0f, 0.0f, 4.0f));
			source->Play();
		}

		float Level()
		{
			return Amplitude(Render(*audio, 0.3f), left, frequency, 0.15f);
		}

		float frequency;
		std::unique_ptr<AudioSystem> audio;
		std::unique_ptr<AudioSource> source;
	};

	// a single surface, so sound passes through it only once
	AudioMeshDescription MakeWall(const AudioMaterial& material, bool isMovable = false)
	{
		AudioMeshDescription mesh;
		mesh.vertices = { { -4.0f, -4.0f, 0.0f }, { -4.0f, 4.0f, 0.0f }, { 4.0f, 4.0f, 0.0f }, { 4.0f, -4.0f, 0.0f } };
		mesh.indices = { 0, 1, 2, 0, 2, 3 };
		mesh.material = material;
		mesh.pose.position = { 0.0f, 0.0f, 2.0f };
		mesh.isMovable = isMovable;

		return mesh;
	}

	struct ReflectionScript
	{
		const AudioMaterial* roomMaterial = nullptr; // no room without it
		bool hasReflections = true;
		float reflectionsVolume = 1.0f;
		unsigned int maxReflectingSources = 16;
	};

	// short burst, so everything after it is tails
	Samples RenderBurst(const ReflectionScript& script)
	{
		AudioSystemOptions options = GetOptions();
		options.SetMaxReflectingSources(script.maxReflectingSources);

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);

		std::vector<std::unique_ptr<AudioGeometry>> room;

		if (script.roomMaterial != nullptr)
			room = MakeRoom(*audio, *script.roomMaterial);

		AudioSourceDescription description;
		description.hasReflections = script.hasReflections;
		description.reflectionsVolume = script.reflectionsVolume;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeBurst(0.8f, 0.08f, 0.02f)), description, MakePose(1.0f, 0.0f, 3.0f));
		source->Play();

		return Render(*audio, 1.0f);
	}

	// long after the burst and its direct sound
	float Tail(const Samples& samples)
	{
		return Rms(samples, 0.15f, 0.9f);
	}

	// offline reflections arrive at once, holding the worker back delays them like a busy one would
	void HoldReflections(AudioSystem& audio, bool isHeld)
	{
		static_cast<SteamAudioSystem&>(audio).GetSimulation().HoldWorker(isHeld);
	}

	bool IsFinished(const AudioSource& source)
	{
		return static_cast<const SteamAudioSource&>(source).IsFinished();
	}

	// a room which is ready, so reflections can be held back before the first source
	struct HeldRoom
	{
		HeldRoom(const std::vector<float>& samples, bool isLooping = false, bool hasRoom = true)
		{
			// enough bounces for a tail which lasts longer than the longest wait
			AudioSystemOptions options = GetOptions();
			options.SetReflectionBounceCount(64);
			audio = AudioSystem::Create(options);

			if (hasRoom)
				room = MakeRoom(*audio, AudioMaterial::Concrete());

			audio->Update(0.0f);

			AudioSourceDescription description;
			description.isLooping = isLooping;
			source = audio->CreateSource(MakeClip(*audio, samples), description, MakePose(1.0f, 0.0f, 3.0f));
		}

		// reflections arrive after the given time of playing
		Samples Play(float holdTime, float length)
		{
			HoldReflections(*audio, holdTime > 0.0f);
			source->Play();

			// counted in blocks, so renders with different hold times have the same length
			const auto render = [&](float blockCount) { return Render(*audio, (blockCount - 0.5f) * blockTime); };
			const float heldCount = std::ceil(holdTime / blockTime - 0.01f);
			Samples samples;

			if (heldCount > 0.0f)
				samples = render(heldCount);

			HoldReflections(*audio, false);
			Append(samples, render(std::ceil(length / blockTime) - heldCount));

			return samples;
		}

		std::unique_ptr<AudioSystem> audio;
		std::vector<std::unique_ptr<AudioGeometry>> room;
		std::unique_ptr<AudioSource> source;
	};

	// 30 ms of noise behind one block of silence, which takes the ramp of the first block
	std::vector<float> MakeShortSound()
	{
		return MakeBurst(0.8f, blockTime, 0.03f);
	}

	// what one wall at the side adds: render with it minus render without it
	Samples RenderWallReflection(float wallSide, const AudioPose& listener)
	{
		const auto render = [&](bool hasWall)
			{
				const std::unique_ptr<AudioSystem> audio = CreateSystem();
				audio->SetListener(listener);

				std::unique_ptr<AudioGeometry> wall;

				if (hasWall)
					wall = audio->CreateGeometry(MakeBox({ 0.25f, 5.0f, 8.0f }, { wallSide * 3.25f, 0.0f, 1.5f }, AudioMaterial::Concrete()));

				AudioSourceDescription description;
				description.isLooping = true;

				const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 1.0f)), description, MakePose(0.0f, 0.0f, 3.0f));
				source->Play();

				return Render(*audio, 0.6f);
			};

		return Subtract(render(true), render(false));
	}
}

TEST_SUITE("Audio")
{
	TEST_CASE("A wall between source and listener occludes")
	{
		OcclusionScene scene;

		const float open = scene.Level();
		CHECK(scene.source->GetOcclusion() == doctest::Approx(1.0f));

		std::unique_ptr<AudioGeometry> wall = scene.audio->CreateGeometry(MakeWall(AudioMaterial::Concrete(), true));

		CHECK(scene.Level() < open * 0.2f);
		CHECK(scene.source->GetOcclusion() < 0.1f);

		SUBCASE("moved away")
		{
			AudioPose away;
			away.position = { 50.0f, 0.0f, 2.0f };
			wall->SetPose(away);
		}

		SUBCASE("destroyed")
		{
			wall.reset();
		}

		CHECK(scene.Level() == doctest::Approx(open).epsilon(0.05));
		CHECK(scene.source->GetOcclusion() == doctest::Approx(1.0f));
	}

	TEST_CASE("Transmission follows the material")
	{
		AudioMaterial material;
		material.transmission = { 0.5f, 0.2f, 0.05f };

		const auto ratio = [&](float frequency)
			{
				OcclusionScene scene(frequency);

				const float open = scene.Level();
				const std::unique_ptr<AudioGeometry> wall = scene.audio->CreateGeometry(MakeWall(material));

				return scene.Level() / open;
			};

		const float low = ratio(100.0f);
		const float high = ratio(15000.0f);

		CHECK(low > 0.25f);
		CHECK(low < 0.75f);
		CHECK(high < low * 0.5f);
	}

	TEST_CASE("Rooms add a tail which depends on their material")
	{
		const AudioMaterial concrete = AudioMaterial::Concrete();
		const AudioMaterial carpet = AudioMaterial::Carpet();

		const float outside = Tail(RenderBurst({}));
		const float inConcrete = Tail(RenderBurst({ &concrete }));
		const float inCarpet = Tail(RenderBurst({ &carpet }));

		CAPTURE(outside);
		CAPTURE(inConcrete);
		CAPTURE(inCarpet);

		CHECK(outside < 0.000001f);
		CHECK(inConcrete > 0.0001f);
		CHECK(inConcrete > inCarpet * 1.5f);
	}

	TEST_CASE("Reflections can be turned off")
	{
		const AudioMaterial concrete = AudioMaterial::Concrete();

		SUBCASE("volume of zero")
		{
			CHECK(Tail(RenderBurst({ &concrete, true, 0.0f })) < 0.000001f);
		}

		SUBCASE("source without reflections")
		{
			CHECK(Tail(RenderBurst({ &concrete, false })) < 0.000001f);
		}

		SUBCASE("no reflecting sources")
		{
			CHECK(Tail(RenderBurst({ &concrete, true, 1.0f, 0 })) < 0.000001f);
		}
	}

	TEST_CASE("Geometry occludes without reflecting sources")
	{
		AudioSystemOptions options = GetOptions();
		options.SetMaxReflectingSources(0);

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
		const std::unique_ptr<AudioGeometry> wall = audio->CreateGeometry(MakeWall(AudioMaterial::Concrete()));

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(440.0f, 0.5f, 0.5f)), {}, MakePose(0.0f, 0.0f, 4.0f));
		source->Play();
		Render(*audio, 0.1f);

		CHECK(source->GetOcclusion() < 0.1f);
	}

	TEST_CASE("Reflections volume of a playing source can be set to zero")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Concrete());

		AudioSourceDescription description;
		description.isLooping = true;

		// silence, a burst and more silence, so the burst comes back every second
		std::vector<float> samples = MakeBurst(0.8f, 0.08f, 0.02f);
		samples.resize(sampleRate, 0.0f);

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, samples), description, MakePose(1.0f, 0.0f, 3.0f));
		source->Play();

		// clip and blocks don't end together, so whole seconds are rendered at once
		const Samples first = Render(*audio, 2.0f);
		CHECK(Rms(first, 0.2f, 0.9f) > 0.0001f);

		source->SetReflectionsVolume(0.0f);

		const Samples second = Render(*audio, 3.0f);

		// more than the duration of reflections after the change, between two bursts
		const float start = static_cast<float>(first.size() / 2) / static_cast<float>(sampleRate);
		CHECK(Rms(second, 4.2f - start, 4.9f - start) < 0.000001f);
	}

	TEST_CASE("Reflections come from the direction of the wall")
	{
		const Samples fromRight = RenderWallReflection(1.0f, {});
		const Samples fromLeft = RenderWallReflection(-1.0f, {});

		// the same wall on the right of the world is on the left of a listener which looks back
		const Samples turned = RenderWallReflection(1.0f, MakePose(0.0f, 0.0f, 0.0f, 3.14159265f));

		CHECK(Rms(fromRight, 0.2f) > 0.001f);
		CHECK(Rms(fromRight, right, 0.2f) > Rms(fromRight, left, 0.2f) * 1.2f);
		CHECK(Rms(fromLeft, left, 0.2f) > Rms(fromLeft, right, 0.2f) * 1.2f);
		CHECK(Rms(turned, left, 0.2f) > Rms(turned, right, 0.2f) * 1.2f);
	}

	TEST_CASE("Rendering 16 reflecting sources is faster than real time")
	{
		for (const bool hasEffects : { false, true })
		{
			CAPTURE(hasEffects);

			AudioSystemOptions options = GetOptions();
			options.SetReflectionDuration(AudioSystemOptions{}.GetReflectionDuration());

			const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
			const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Concrete());
			const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeNoise(0.1f, 1.0f));

			AudioSourceDescription description;
			description.isLooping = true;

			std::vector<std::unique_ptr<AudioSource>> sources;

			for (unsigned int i = 0; i < 16; i++)
			{
				const float x = -3.0f + 2.0f * static_cast<float>(i % 4);
				const float z = 1.0f + 1.5f * static_cast<float>(i / 4);

				sources.push_back(audio->CreateSource(clip, description, MakePose(x, 0.0f, z)));

				if (hasEffects)
				{
					sources.back()->AddEffect(std::make_shared<AudioEchoEffect>(0.35f, 0.4f, 0.35f));
					sources.back()->AddEffect(std::make_shared<AudioReverbEffect>(2.0f, 0.5f, 0.3f));
				}

				sources.back()->Play();
			}

			audio->Update(blockTime);

			std::vector<float> block(frameSize * 2);
			std::chrono::duration<float> elapsed{};

			// only rendering is measured, online the simulation runs on its own thread
			for (unsigned int i = 0; i < sampleRate / frameSize; i++)
			{
				audio->Update(blockTime);

				const auto start = std::chrono::steady_clock::now();
				audio->Render(block);
				elapsed += std::chrono::steady_clock::now() - start;
			}

			MESSAGE("rendering 1 s of audio with 16 reflecting sources" << std::string(hasEffects ? ", each with echo and reverb," : "") << " took " << elapsed.count() << " s");

			CHECK(audio->GetPlayingSourceCount() == 16);

#ifndef _DEBUG
			CHECK(elapsed.count() < 1.0f);
#endif
		}
	}

	TEST_CASE("Only the nearest sources get reflections")
	{
		constexpr float frequencies[3] = { 400.0f, 1100.0f, 2900.0f };

		// reflections alone, of three sources of which two may reflect
		const auto render = [&](unsigned int maxReflectingSources)
			{
				AudioSystemOptions options = GetOptions();
				options.SetMaxReflectingSources(maxReflectingSources);

				const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
				const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Concrete());

				AudioSourceDescription description;
				description.isLooping = true;

				const AudioPose poses[3] = { MakePose(1.0f, 0.0f, 1.0f), MakePose(-2.0f, 0.0f, 2.0f), MakePose(2.0f, 0.0f, 5.0f) };

				std::unique_ptr<AudioSource> sources[3];

				for (unsigned int i = 0; i < 3; i++)
				{
					sources[i] = audio->CreateSource(MakeClip(*audio, MakeTone(frequencies[i], 0.3f, 1.0f)), description, poses[i]);
					sources[i]->Play();
				}

				Samples samples = Render(*audio, 0.8f);

				// the nearest and the farthest trade places
				sources[0]->Teleport(poses[2]);
				sources[2]->Teleport(poses[0]);

				Append(samples, Render(*audio, 2.0f));

				return samples;
			};

		const Samples dry = render(0);
		const Samples wet = render(2);
		const Samples reflections = Subtract(wet, dry);

		const auto level = [&](unsigned int source, float start, float end)
			{
				return Amplitude(reflections, left, frequencies[source], start, end) + Amplitude(reflections, right, frequencies[source], start, end);
			};

		// a source without reflections has next to nothing of them compared with one which has them
		const auto check = [&](unsigned int excluded, unsigned int first, unsigned int second, float start, float end)
			{
				const float weakest = std::min(level(first, start, end), level(second, start, end));

				CHECK(weakest > 0.04f);
				CHECK(level(excluded, start, end) < weakest * 0.01f);
			};

		// before the swap the third source is the farthest
		check(2, 0, 1, 0.3f, 0.8f);

		// after it the first one is, its tail has passed after the duration of reflections
		check(0, 1, 2, 2.2f, 2.7f);
	}

	TEST_CASE("Reflections which arrive after a short sound ended are still in time")
	{
		HeldRoom reference(MakeShortSound());
		const Samples immediate = reference.Play(0.0f, 1.0f);

		for (const float holdTime : { 0.05f, 0.2f, 0.45f })
		{
			CAPTURE(holdTime);

			HeldRoom held(MakeShortSound());
			const Samples late = held.Play(holdTime, 1.0f);

			// after the fade in nothing differs from reflections which were there from the start
			const float joined = holdTime + 4.0f * blockTime;
			const size_t first = static_cast<size_t>(joined * sampleRate) * 2;

			const Samples lateTail(late.begin() + first, late.end());
			const Samples immediateTail(immediate.begin() + first, immediate.begin() + late.size());

			CAPTURE(Rms(lateTail));
			CAPTURE(MaxDifference(lateTail, immediateTail));
			CHECK(Rms(lateTail) > 0.001f);
			CHECK(MaxDifference(lateTail, immediateTail) < Peak(immediateTail) * 0.01f);

			// freed once the tail is over
			Render(*held.audio, 1.0f);
			CHECK(IsFinished(*held.source));
		}

		// repeatable
		HeldRoom first(MakeShortSound());
		HeldRoom second(MakeShortSound());
		CHECK(MaxDifference(first.Play(0.2f, 1.0f), second.Play(0.2f, 1.0f)) == 0.0f);
	}

	TEST_CASE("A short sound does not wait for reflections which do not come")
	{
		// held for too long
		HeldRoom late(MakeShortSound());
		const Samples samples = late.Play(0.8f, 1.2f);
		CHECK(Rms(samples, 0.8f) == 0.0f);
		CHECK(IsFinished(*late.source));

		// without geometry none are expected
		HeldRoom outside(MakeShortSound(), false, false);
		outside.Play(0.1f, 0.1f);
		CHECK(IsFinished(*outside.source));

		// still waiting with a room
		HeldRoom waiting(MakeShortSound());
		HoldReflections(*waiting.audio, true);
		waiting.source->Play();
		Render(*waiting.audio, 0.3f);
		CHECK_FALSE(waiting.source->IsPlaying());
		CHECK_FALSE(IsFinished(*waiting.source));
		CHECK(waiting.audio->GetPlayingSourceCount() == 0);
		Render(*waiting.audio, 0.4f);
		CHECK(IsFinished(*waiting.source));
	}

	TEST_CASE("Stop, restart and Pause of a sound which waits for reflections")
	{
		HeldRoom reference(MakeShortSound());
		const Samples immediate = reference.Play(0.0f, 0.8f);

		HeldRoom stopped(MakeShortSound());
		HoldReflections(*stopped.audio, true);
		stopped.source->Play();
		Render(*stopped.audio, 0.1f);
		stopped.source->Stop();
		HoldReflections(*stopped.audio, false);
		CHECK(Rms(Render(*stopped.audio, 0.5f)) == 0.0f);

		// nothing of the first start is left after a restart
		HeldRoom restarted(MakeShortSound());
		HoldReflections(*restarted.audio, true);
		restarted.source->Play();
		Render(*restarted.audio, 10.0f * blockTime);
		restarted.source->Stop();
		restarted.source->Play();
		const Samples again = restarted.Play(10.0f * blockTime, 0.8f);

		const size_t first = 14 * frameSize * 2;
		const Samples againTail(again.begin() + first, again.end());
		const Samples immediateTail(immediate.begin() + first, immediate.begin() + again.size());
		CHECK(MaxDifference(againTail, immediateTail) < Peak(immediateTail) * 0.01f);

		// the tail of what played before a pause still comes
		HeldRoom paused(MakeNoise(0.5f, 0.3f));
		HoldReflections(*paused.audio, true);
		paused.source->Play();
		Render(*paused.audio, 0.1f);
		paused.source->Pause();
		Render(*paused.audio, 0.1f);
		HoldReflections(*paused.audio, false);
		CHECK(Rms(Render(*paused.audio, 0.3f), 0.05f) > 0.001f);
		CHECK_FALSE(IsFinished(*paused.source));

		paused.source->Play();
		Render(*paused.audio, 2.0f);
		CHECK(IsFinished(*paused.source));
	}

	TEST_CASE("Reflections which join a long sound make no click")
	{
		const std::vector<float> tone = MakeTone(200.0f, 0.3f, 1.0f);

		HeldRoom reference(tone, true);
		const Samples immediate = reference.Play(0.0f, 2.5f);

		// the biggest step of the finished mix, which the tone makes by itself
		const Samples settled(immediate.begin() + sampleRate * 3, immediate.end());
		const float steady = BiggestStep(settled);

		// the longer one is past the history which a voice keeps
		for (const float holdTime : { 0.1f, 0.8f })
		{
			CAPTURE(holdTime);

			HeldRoom held(tone, true);
			const Samples late = held.Play(holdTime, 2.5f);

			CAPTURE(steady);
			CAPTURE(BiggestStep(late));
			CHECK(BiggestStep(late) <= steady * 1.5f);

			// the same level once the missing input has rung out
			const size_t first = static_cast<size_t>((holdTime + 1.1f) * sampleRate) * 2;
			const Samples lateTail(late.begin() + first, late.end());
			const Samples immediateTail(immediate.begin() + first, immediate.begin() + late.size());
			CHECK(MaxDifference(lateTail, immediateTail) < Peak(immediateTail) * 0.01f);
		}
	}

	TEST_CASE("Sixteen sounds joining their reflections at once stay within the block time")
	{
		AudioSystemOptions options = GetOptions();
		options.SetReflectionDuration(AudioSystemOptions{}.GetReflectionDuration());

		std::chrono::duration<float> joining = std::chrono::seconds(1);
		std::chrono::duration<float> joined = std::chrono::seconds(1);

		// the best of some runs, so other programs do not count
		for (unsigned int run = 0; run < 3; run++)
		{
			const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
			const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Concrete());
			const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeNoise(0.1f, 1.0f));
			audio->Update(0.0f);
			HoldReflections(*audio, true);

			AudioSourceDescription description;
			description.isLooping = true;

			std::vector<std::unique_ptr<AudioSource>> sources;

			for (unsigned int i = 0; i < 16; i++)
			{
				sources.push_back(audio->CreateSource(clip, description, MakePose(-3.0f + 2.0f * static_cast<float>(i % 4), 0.0f, 1.0f + 1.5f * static_cast<float>(i / 4))));
				sources.back()->Play();
			}

			// longer than the history, which is as full as it gets
			Render(*audio, 0.7f);
			HoldReflections(*audio, false);
			audio->Update(blockTime);

			std::vector<float> block(frameSize * 2);

			const auto render = [&]()
				{
					const auto start = std::chrono::steady_clock::now();
					audio->Render(block);

					return std::chrono::duration<float>(std::chrono::steady_clock::now() - start);
				};

			joining = std::min(joining, render());
			audio->Update(blockTime);
			joined = std::min(joined, render());
		}

		MESSAGE("the block in which 16 sounds join took " << joining.count() * 1000.0f << " ms, the next one " << joined.count() * 1000.0f << " ms");

#ifndef _DEBUG
		CHECK(joining.count() < blockTime);
#endif
	}

	TEST_CASE("A sound which is played again after it was over has its reflections again")
	{
		HeldRoom room(MakeShortSound());

		const Samples first = room.Play(0.2f, 1.0f);

		for (int i = 0; i < 1000 && !IsFinished(*room.source); i++)
			Render(*room.audio, blockTime);

		REQUIRE(IsFinished(*room.source));
		Render(*room.audio, 0.2f);

		const Samples second = room.Play(0.2f, 1.0f);
		const float tail = Rms(first, 0.25f, 0.9f);

		// other rays are cast, so the tail is not the same sample for sample
		CHECK(tail > 0.0001f);
		CHECK(Rms(second, 0.25f, 0.9f) > tail * 0.7f);
		CHECK(Rms(second, 0.25f, 0.9f) < tail * 1.4f);
	}

	TEST_CASE("A sound which is played again while its tail rings keeps that tail")
	{
		HeldRoom reference(MakeShortSound());
		const Samples once = reference.Play(0.0f, 1.0f);

		HeldRoom repeated(MakeShortSound());
		Samples twice = repeated.Play(0.0f, 0.3f);
		const size_t offset = twice.size();

		repeated.source->Play();
		Append(twice, Render(*repeated.audio, static_cast<float>((once.size() - offset) / (frameSize * 2)) * blockTime - 0.5f * blockTime));

		REQUIRE(twice.size() == once.size());

		// each of the two is heard once, the first goes on as if nothing happened
		Samples expected = once;

		for (size_t i = offset; i < expected.size(); i++)
			expected[i] += once[i - offset];

		CHECK(Rms(once, 0.35f, 0.5f) > 0.0001f);
		CHECK(MaxDifference(twice, expected) < 0.0001f);

		// Stop still cuts it
		repeated.source->Stop();
		Render(*repeated.audio, 0.05f);
		CHECK(Peak(Render(*repeated.audio, 0.2f)) == 0.0f);
	}

	TEST_CASE("A sound which is played again before its reflections arrived has them for both")
	{
		const auto render = [](bool isRepeated)
			{
				HeldRoom room(MakeShortSound());
				HoldReflections(*room.audio, true);
				room.source->Play();

				Samples samples = Render(*room.audio, 0.1f);

				if (isRepeated)
					room.source->Play();

				Append(samples, Render(*room.audio, 0.2f));
				HoldReflections(*room.audio, false);
				Append(samples, Render(*room.audio, 0.7f));

				return samples;
			};

		const Samples once = render(false);
		const Samples twice = render(true);
		const float tail = Rms(once, 0.45f, 1.0f);

		// two bursts of noise at another time each add their energy
		CHECK(tail > 0.0001f);
		CHECK(Rms(twice, 0.45f, 1.0f) > tail * 1.2f);
		CHECK(Rms(twice, 0.45f, 1.0f) < tail * 1.8f);
	}

	TEST_CASE("A short one-shot lives until its reflections are over with the real worker")
	{
		for (const bool hasRoom : { true, false })
		{
			CAPTURE(hasRoom);

			AudioSystemOptions options = GetOptions();
			options.SetOffline(false);
			options.SetReflectionDuration(AudioSystemOptions{}.GetReflectionDuration());

			const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
			audio->GetMasterBus().SetVolume(0.0f);

			std::vector<std::unique_ptr<AudioGeometry>> room;

			if (hasRoom)
				room = MakeRoom(*audio, AudioMaterial::Concrete());

			// shorter than one block, so no run of the worker can be done before the sound is over
			const std::unique_ptr<AudioSource> once = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.005f)), {}, MakePose(1.0f, 0.0f, 2.0f));
			const SteamAudioSource& backend = static_cast<SteamAudioSource&>(*once);

			// the second time the source still has what is left of its first results
			for (const int play : { 1, 2 })
			{
				CAPTURE(play);

				once->Play();

				const auto start = std::chrono::steady_clock::now();
				float finishedAfter = 0.0f;

				while (finishedAfter == 0.0f && std::chrono::steady_clock::now() - start < std::chrono::seconds(5))
				{
					audio->Update(0.01f);
					std::this_thread::sleep_for(std::chrono::milliseconds(10));

					if (backend.IsFinished())
						finishedAfter = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
				}

				MESSAGE("play " << play << " finished after " << finishedAfter << " s");

				REQUIRE(finishedAfter > 0.0f); // it is over in the end

				// with a room the tail of the reflections is played, without one the sound ends at once
				if (hasRoom)
					CHECK(finishedAfter > 1.2f);
				else
					CHECK(finishedAfter < 0.5f);

				// long enough for runs which leave the silent source out
				for (int i = 0; i < 30; i++)
				{
					audio->Update(0.01f);
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
			}
		}
	}

	TEST_CASE("Online sources get reflections from the worker thread")
	{
		AudioSystemOptions options = GetOptions();
		options.SetOffline(false);
		options.SetReflectionDuration(AudioSystemOptions{}.GetReflectionDuration());

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);

		// silent, but the data still runs through the convolution
		audio->GetMasterBus().SetVolume(0.0f);

		const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Concrete());

		AudioSourceDescription description;
		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.3f)), description, MakePose(1.0f, 0.0f, 2.0f));
		const std::unique_ptr<AudioSource> once = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.2f)), {}, MakePose(-1.0f, 0.0f, 2.0f));
		source->Play();
		once->Play();

		const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);

		while (std::chrono::steady_clock::now() < end)
		{
			audio->Update(0.01f);
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}

		// the public interface does not tell, so this looks into the backend
		const SteamAudioSimulation::Emitter* pEmitter = static_cast<SteamAudioSource&>(*source).GetEmitter();

		REQUIRE(pEmitter != nullptr);
		CHECK(pEmitter->isSelected);
		CHECK(pEmitter->hasCurrentIr);
		CHECK(pEmitter->reflectionsIr != nullptr);

		// the audio thread is running
		CHECK_FALSE(once->IsPlaying());
		CHECK(source->IsPlaying());
	}
}
