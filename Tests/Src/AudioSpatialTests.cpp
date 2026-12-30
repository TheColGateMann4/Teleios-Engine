// position of sources: HRTF and panning, distance, air absorption, directivity and Doppler
#include "AudioTestTools.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace AudioTestTools;

namespace
{
	constexpr float halfPi = 1.57079633f;

	// broadband noise from one looping source
	Samples RenderAt(const AudioPose& sourcePose, const AudioPose& listenerPose = {}, AudioOutputMode mode = AudioOutputMode::Headphones, AudioSourceDescription description = PlainSpatial())
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		audio->SetOutputMode(mode);
		audio->SetListener(listenerPose);

		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 1.0f)), description, sourcePose);
		source->Play();

		return Render(*audio, 0.5f);
	}

	float Level(float distance, float minDistance = 1.0f, float maxDistance = 100.0f)
	{
		AudioSourceDescription description = PlainSpatial();
		description.minDistance = minDistance;
		description.maxDistance = maxDistance;

		return Rms(RenderAt(MakePose(0.0f, 0.0f, distance), {}, AudioOutputMode::Headphones, description), 0.1f);
	}

	// tone of 1000 Hz, moved every frame
	Samples RenderMoving(const std::function<void(AudioSystem&, AudioSource&, float)>& move, const AudioPose& start, float dopplerFactor = 1.0f)
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		AudioSourceDescription description = PlainSpatial();
		description.isLooping = true;
		description.dopplerFactor = dopplerFactor;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(1000.0f, 0.8f, 1.0f)), description, start);
		source->Play();

		return Render(*audio, 0.8f, [&](float time) { move(*audio, *source, time); });
	}

	float Frequency(const Samples& samples)
	{
		// after the smoothing of the first changes
		return PeakFrequency(samples, left, 800.0f, 1200.0f, 0.3f, 0.6f);
	}
}

TEST_SUITE("Audio")
{
	TEST_CASE("Sources on the sides are louder in the ear of that side")
	{
		for (const AudioOutputMode mode : { AudioOutputMode::Headphones, AudioOutputMode::Speakers })
		{
			CAPTURE(static_cast<int>(mode));

			const float factor = mode == AudioOutputMode::Headphones ? 1.5f : 2.0f;

			const Samples fromRight = RenderAt(MakePose(2.0f, 0.0f, 0.0f), {}, mode);
			const Samples fromLeft = RenderAt(MakePose(-2.0f, 0.0f, 0.0f), {}, mode);
			const Samples fromFront = RenderAt(MakePose(0.0f, 0.0f, 2.0f), {}, mode);

			CHECK(Rms(fromRight, right, 0.1f) > Rms(fromRight, left, 0.1f) * factor);
			CHECK(Rms(fromLeft, left, 0.1f) > Rms(fromLeft, right, 0.1f) * factor);

			// mirrored
			CHECK(Rms(fromRight, right, 0.1f) == doctest::Approx(Rms(fromLeft, left, 0.1f)).epsilon(0.15));
			CHECK(Rms(fromFront, right, 0.1f) == doctest::Approx(Rms(fromFront, left, 0.1f)).epsilon(0.15));
		}
	}

	TEST_CASE("Rotation of the listener is respected")
	{
		// yaw of 90 degrees turns the listener from +Z to +X, which leaves a source in +Z on its left
		const Samples turnedRight = RenderAt(MakePose(0.0f, 0.0f, 2.0f), MakePose(0.0f, 0.0f, 0.0f, halfPi));
		const Samples turnedLeft = RenderAt(MakePose(0.0f, 0.0f, 2.0f), MakePose(0.0f, 0.0f, 0.0f, -halfPi));

		CHECK(Rms(turnedRight, left, 0.1f) > Rms(turnedRight, right, 0.1f) * 1.5f);
		CHECK(Rms(turnedLeft, right, 0.1f) > Rms(turnedLeft, left, 0.1f) * 1.5f);
	}

	TEST_CASE("Front, back, above and below differ in their spectrum")
	{
		const Samples front = RenderAt(MakePose(0.0f, 0.0f, 2.0f));
		const Samples back = RenderAt(MakePose(0.0f, 0.0f, -2.0f));
		const Samples above = RenderAt(MakePose(0.0f, 2.0f, 0.0f));
		const Samples below = RenderAt(MakePose(0.0f, -2.0f, 0.0f));

		// identical directions would give 0 dB
		CHECK(SpectralDifference(front, back) > 1.5f);
		CHECK(SpectralDifference(above, below) > 1.5f);
	}

	TEST_CASE("Loudness halves when the distance doubles")
	{
		const float closest = Level(2.0f);
		const float middle = Level(4.0f);
		const float farthest = Level(8.0f);

		CHECK(middle == doctest::Approx(closest * 0.5f).epsilon(0.02));
		CHECK(farthest == doctest::Approx(middle * 0.5f).epsilon(0.02));
	}

	TEST_CASE("Within the minimal distance the volume is full")
	{
		const float full = Level(4.0f, 4.0f);

		CHECK(Level(1.0f, 4.0f) == doctest::Approx(full).epsilon(0.02));
		CHECK(Level(2.0f, 4.0f) == doctest::Approx(full).epsilon(0.02));
		CHECK(Level(8.0f, 4.0f) == doctest::Approx(full * 0.5f).epsilon(0.02));
	}

	TEST_CASE("Sources are silent from the maximal distance")
	{
		CHECK(Level(10.0f, 1.0f, 20.0f) > 0.001f);
		CHECK(Level(20.0f, 1.0f, 20.0f) < 0.000001f);
		CHECK(Level(30.0f, 1.0f, 20.0f) < 0.000001f);

		// faded in smoothly before it, so it is quieter than 1 / distance alone
		CHECK(Level(19.0f, 1.0f, 20.0f) < Level(10.0f, 1.0f, 20.0f) * 0.25f);
	}

	TEST_CASE("Air absorbs high frequencies more than low ones")
	{
		const auto level = [](float frequency, bool hasAirAbsorption)
			{
				const std::unique_ptr<AudioSystem> audio = CreateSystem();

				AudioSourceDescription description = PlainSpatial();
				description.isLooping = true;
				description.maxDistance = 200.0f;
				description.hasAirAbsorption = hasAirAbsorption;

				const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(frequency, 0.8f, 1.0f)), description, MakePose(0.0f, 0.0f, 80.0f));
				source->Play();

				return Amplitude(Render(*audio, 0.5f), left, frequency, 0.2f);
			};

		const float low = level(100.0f, true) / level(100.0f, false);
		const float high = level(15000.0f, true) / level(15000.0f, false);

		CHECK(low > 0.85f);
		CHECK(high < 0.5f);
	}

	TEST_CASE("Behind a directional source it is much quieter")
	{
		AudioSourceDescription description = PlainSpatial();
		description.directivity = 1.0f;

		// the source looks at +Z, away from the listener, or back at it
		const float behind = Rms(RenderAt(MakePose(0.0f, 0.0f, 3.0f), {}, AudioOutputMode::Headphones, description), 0.1f);
		const float inFront = Rms(RenderAt(MakePose(0.0f, 0.0f, 3.0f, 2.0f * halfPi), {}, AudioOutputMode::Headphones, description), 0.1f);
		const float aside = Rms(RenderAt(MakePose(0.0f, 0.0f, 3.0f, halfPi), {}, AudioOutputMode::Headphones, description), 0.1f);
		const float omnidirectional = Rms(RenderAt(MakePose(0.0f, 0.0f, 3.0f)), 0.1f);

		CHECK(inFront == doctest::Approx(omnidirectional).epsilon(0.02));
		CHECK(behind < inFront * 0.1f);
		CHECK(aside == doctest::Approx(inFront * 0.5f).epsilon(0.05));
	}

	TEST_CASE("Doppler changes the frequency of moving sources")
	{
		constexpr float speed = 34.3f; // a tenth of the speed of sound

		const AudioPose start = MakePose(0.0f, 0.0f, 40.0f);
		const auto approach = [=](AudioSystem&, AudioSource& source, float time) { source.SetPose(MakePose(0.0f, 0.0f, 40.0f - speed * time)); };
		const auto recede = [=](AudioSystem&, AudioSource& source, float time) { source.SetPose(MakePose(0.0f, 0.0f, 10.0f + speed * time)); };

		CHECK(Frequency(RenderMoving(approach, start)) == doctest::Approx(1000.0f / 0.9f).epsilon(0.02));
		CHECK(Frequency(RenderMoving(recede, MakePose(0.0f, 0.0f, 10.0f))) == doctest::Approx(1000.0f / 1.1f).epsilon(0.02));

		// turned off
		CHECK(Frequency(RenderMoving(approach, start, 0.0f)) == doctest::Approx(1000.0f).epsilon(0.005));
	}

	TEST_CASE("Doppler changes the frequency for a moving listener")
	{
		const auto move = [](AudioSystem& audio, AudioSource&, float time) { audio.SetListener(MakePose(0.0f, 0.0f, 34.3f * time)); };

		CHECK(Frequency(RenderMoving(move, MakePose(0.0f, 0.0f, 40.0f))) == doctest::Approx(1100.0f).epsilon(0.02));
	}

	TEST_CASE("A jump of the listener does not change the pitch")
	{
		bool hasJumped = false;

		// 20 metres towards the source, and the same pose is set again as a scene would do
		const auto jump = [&](AudioSystem& audio, AudioSource&, float time)
			{
				const AudioPose pose = MakePose(0.0f, 0.0f, 20.0f);

				if (time < 0.39f)
					return;

				if (!hasJumped)
					audio.TeleportListener(pose);

				audio.SetListener(pose);
				hasJumped = true;
			};

		const Samples samples = RenderMoving(jump, MakePose(0.0f, 0.0f, 40.0f));

		for (float start = 0.37f; start < 0.55f; start += 0.02f)
		{
			CAPTURE(start);
			CHECK(PeakFrequency(samples, left, 400.0f, 2200.0f, start, start + 0.04f) == doctest::Approx(1000.0f).epsilon(0.005));
		}

		// movement after a jump counts again
		const auto moveOn = [](AudioSystem& audio, AudioSource&, float time)
			{
				if (time < 0.1f)
					audio.TeleportListener(MakePose(0.0f, 0.0f, 0.0f));
				else
					audio.SetListener(MakePose(0.0f, 0.0f, 34.3f * (time - 0.1f)));
			};

		CHECK(Frequency(RenderMoving(moveOn, MakePose(0.0f, 0.0f, 40.0f))) == doctest::Approx(1100.0f).epsilon(0.02));
	}

	TEST_CASE("Leaving and entering the range of a playing source makes no click")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		AudioSourceDescription description = PlainSpatial();
		description.isLooping = true;
		description.maxDistance = 20.0f;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(200.0f, 0.8f, 1.0f)), description, MakePose(3.0f, 0.0f, 0.0f));
		source->Play();

		const float steady = BiggestStep(Render(*audio, 0.2f));

		// out of range from 0.1 s to 0.7 s
		const Samples samples = Render(*audio, 1.0f, [&](float time)
			{
				audio->TeleportListener(MakePose(0.0f, 0.0f, time >= 0.1f && time < 0.7f ? -50.0f : 0.0f));
			});

		CAPTURE(steady);
		CHECK(BiggestStep(samples) <= steady * 1.5f);
		CHECK(Rms(samples, 0.5f, 0.7f) == 0.0f);
		CHECK(Rms(samples, 0.9f) > 0.1f);
	}

	TEST_CASE("Teleport does not change the pitch")
	{
		const auto jump = [](AudioSystem&, AudioSource& source, float time) { source.Teleport(MakePose(0.0f, 0.0f, 10.0f + 34.3f * time)); };

		CHECK(Frequency(RenderMoving(jump, MakePose(0.0f, 0.0f, 10.0f))) == doctest::Approx(1000.0f).epsilon(0.005));
	}

	TEST_CASE("Switching the output mode while playing makes no click")
	{
		for (const bool hasReflections : { false, true })
		{
			CAPTURE(hasReflections);

			const std::unique_ptr<AudioSystem> audio = CreateSystem();

			std::vector<std::unique_ptr<AudioGeometry>> room;

			if (hasReflections)
				room = MakeRoom(*audio, AudioMaterial::Concrete());

			AudioSourceDescription description = PlainSpatial();
			description.isLooping = true;
			description.hasReflections = hasReflections;

			const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(200.0f, 0.8f, 1.0f)), description, MakePose(2.0f, 0.0f, 1.0f));
			source->Play();

			Render(*audio, 1.2f); // the start and the growth of reflections are not part of the test

			// biggest step which the tone makes by itself in either mode
			float steady = BiggestStep(Render(*audio, 0.1f));
			audio->SetOutputMode(AudioOutputMode::Speakers);
			Render(*audio, 0.1f);
			steady = std::max(steady, BiggestStep(Render(*audio, 0.1f)));
			audio->SetOutputMode(AudioOutputMode::Headphones);
			Render(*audio, 0.1f);

			Samples samples = Render(*audio, 0.1f);

			// switched at several phases of the tone
			for (unsigned int i = 0; i < 6; i++)
			{
				audio->SetOutputMode(i % 2 == 0 ? AudioOutputMode::Speakers : AudioOutputMode::Headphones);
				Append(samples, Render(*audio, blockTime * static_cast<float>(5 + i % 3)));
			}

			CAPTURE(steady);
			CHECK(BiggestStep(samples) <= steady * 2.0f);
		}
	}

	TEST_CASE("A source which starts with speakers is panned from the first block")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		audio->SetOutputMode(AudioOutputMode::Speakers);

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.5f)), PlainSpatial(), MakePose(2.0f, 0.0f, 0.0f));
		source->Play();

		const Samples samples = Render(*audio, 0.2f);

		CHECK(Rms(samples, 0, 0.0f, blockTime) < Rms(samples, 1, 0.0f, blockTime) * 0.1f);
	}

	TEST_CASE("A source which circles quickly moves smoothly on speakers")
	{
		constexpr float radius = 2.0f;
		constexpr float angularSpeed = 4.0f * 3.14159265f; // two rounds in a second

		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		audio->SetOutputMode(AudioOutputMode::Speakers);

		AudioSourceDescription description = PlainSpatial();
		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(200.0f, 0.8f, 1.0f)), description, MakePose(radius, 0.0f, 0.0f));
		source->Play();

		// at the side one speaker has the whole tone, which gives its biggest step
		Render(*audio, 0.1f);
		const float steady = BiggestStep(Render(*audio, 0.2f));

		const Samples samples = Render(*audio, 1.0f, [&](float time)
			{
				source->SetPose(MakePose(radius * std::cos(angularSpeed * time), 0.0f, radius * std::sin(angularSpeed * time)));
			});

		CAPTURE(steady);
		CAPTURE(BiggestStep(samples));
		CHECK(BiggestStep(samples) <= steady * 1.2f);

		// it did move from one speaker to the other
		CHECK(Rms(samples, left, 0.23f, 0.27f) > Rms(samples, right, 0.23f, 0.27f) * 5.0f);
		CHECK(Rms(samples, right, 0.48f, 0.52f) > Rms(samples, left, 0.48f, 0.52f) * 5.0f);
	}

	TEST_CASE("A system which starts with speakers keeps the attack")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		audio->SetOutputMode(AudioOutputMode::Speakers);

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.5f)), PlainSpatial(), MakePose(0.0f, 0.0f, 1.0f));
		source->Play();

		const Samples samples = Render(*audio, 0.2f);

		// the first block is as loud as later ones, not faded in from the other mode
		CHECK(Rms(samples, 0.0f, blockTime) > Rms(samples, 0.1f) * 0.7f);
	}

	TEST_CASE("Default HRTF is symmetric for straight-ahead and mirrored side sources")
	{
		const auto render = [](const AudioPose& pose, const std::vector<float>& clipSamples)
			{
				const std::unique_ptr<AudioSystem> audio = CreateSystem();
				audio->SetOutputMode(AudioOutputMode::Headphones);

				AudioSourceDescription description = PlainSpatial();
				description.isLooping = true;

				const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, clipSamples), description, pose);
				source->Play();

				return Render(*audio, 0.5f);
			};

		const std::vector<float> noise = MakeNoise(0.5f, 0.5f);
		const Samples frontNoise = render(MakePose(0.0f, 0.0f, 2.0f), noise);
		const float frontLeft = Rms(frontNoise, left, 0.1f);
		const float frontRight = Rms(frontNoise, right, 0.1f);

		REQUIRE(frontLeft > 0.01f);
		REQUIRE(frontRight > 0.01f);
		CHECK(std::abs(20.0f * std::log10(frontLeft / frontRight)) < 0.2f);

		const Samples frontTone = render(MakePose(0.0f, 0.0f, 2.0f), MakeTone(8000.0f, 0.5f, 0.5f));
		const float toneLeft = Rms(frontTone, left, 0.1f);
		const float toneRight = Rms(frontTone, right, 0.1f);

		REQUIRE(toneLeft > 0.01f);
		REQUIRE(toneRight > 0.01f);
		CHECK(std::abs(20.0f * std::log10(toneLeft / toneRight)) < 0.2f);

		const Samples fromRight = render(MakePose(2.0f, 0.0f, 0.0f), noise);
		const Samples fromLeft = render(MakePose(-2.0f, 0.0f, 0.0f), noise);
		const float rightNear = Rms(fromRight, right, 0.1f);
		const float leftNear = Rms(fromLeft, left, 0.1f);
		const float rightFar = Rms(fromRight, left, 0.1f);
		const float leftFar = Rms(fromLeft, right, 0.1f);

		REQUIRE(rightNear > 0.01f);
		REQUIRE(rightFar > 0.001f);
		CHECK(rightNear == doctest::Approx(leftNear).epsilon(0.02));
		CHECK(rightFar == doctest::Approx(leftFar).epsilon(0.02));
	}

	TEST_CASE("Sources beyond HRTF max distance fall back to panning without clicks")
	{
		AudioSystemOptions options = GetOptions();
		options.SetHrtfMaxDistance(5.0f);

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
		audio->SetOutputMode(AudioOutputMode::Headphones);

		std::vector<float> tone = MakeTone(200.0f, 0.8f, 2.0f);
		constexpr size_t fade = sampleRate / 100;

		for (size_t i = 0; i < fade; i++)
		{
			const float gain = static_cast<float>(i) / static_cast<float>(fade);

			tone[i] *= gain;
			tone[tone.size() - 1 - i] *= gain;
		}

		AudioSourceDescription description = PlainSpatial();
		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, tone), description, MakePose(3.0f, 0.0f, 0.0f));
		source->Play();

		Render(*audio, 0.2f);
		CHECK_FALSE(source->IsUsingCheapSpatial());

		Samples samples = Render(*audio, 0.5f, [&](float time)
			{
				const float progress = std::min(time / 0.48f, 1.0f);
				source->SetPose(MakePose(3.0f + 5.0f * progress, 0.0f, 0.0f));
			});

		const Samples farSamples = Render(*audio, 0.2f);
		Append(samples, farSamples);

		CHECK(source->IsUsingCheapSpatial());
		CHECK(Rms(farSamples, right, 0.05f) > Rms(farSamples, left, 0.05f) * 1.5f);

		Append(samples, Render(*audio, 0.5f, [&](float time)
			{
				const float progress = std::min(time / 0.48f, 1.0f);
				source->SetPose(MakePose(8.0f - 5.0f * progress, 0.0f, 0.0f));
			}));

		source->SetPose(MakePose(3.0f, 0.0f, 0.0f));
		Append(samples, Render(*audio, 0.1f));

		CHECK_FALSE(source->IsUsingCheapSpatial());
		CHECK(BiggestStep(samples) < 0.1f);
	}
}
