// effects of sources and buses
#include "AudioTestTools.h"

#include "Audio/SteamAudio/SteamAudioSource.h"

#include <doctest/doctest.h>

using namespace AudioTestTools;

namespace
{
	// non spatial source, optionally with an effect on itself or on its bus
	Samples RenderEffect(const std::vector<float>& input, std::shared_ptr<AudioEffect> effect = nullptr, bool isOnBus = false, float seconds = 0.5f)
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::unique_ptr<AudioBus> bus = audio->CreateBus("effects");

		AudioSourceDescription description = NonSpatial();
		description.bus = bus.get();

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, input), description);

		if (effect != nullptr)
		{
			if (isOnBus)
				bus->AddEffect(effect);
			else
				source->AddEffect(effect);
		}

		source->Play();

		return Render(*audio, seconds);
	}

	// position of the loudest frame in the range
	size_t LoudestFrame(const Samples& samples, size_t first, size_t last)
	{
		size_t loudest = first;

		for (size_t frame = first; frame < last; frame++)
			if (std::fabs(samples[frame * 2]) > std::fabs(samples[loudest * 2]))
				loudest = frame;

		return loudest;
	}

	Samples Part(const Samples& samples, float start, float end)
	{
		return Samples(samples.begin() + static_cast<size_t>(start * sampleRate) * 2, samples.begin() + static_cast<size_t>(end * sampleRate) * 2);
	}

	enum class Blocker
	{
		None,
		Distance,
		Wall
	};

	// 0.3 s from a source on the right with an effect. From 0.5 s the listener can't hear it until the given time
	Samples RenderBlockedTail(AudioOutputMode mode, std::shared_ptr<AudioEffect> effect, Blocker blocker, float back, const std::vector<float>& input)
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		audio->SetOutputMode(mode);

		AudioSourceDescription description = PlainSpatial();
		description.hasOcclusion = true;
		description.hasTransmission = true;
		description.maxDistance = 20.0f;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, input), description, MakePose(3.0f, 0.0f, 0.0f));
		source->AddEffect(std::move(effect));
		source->Play();

		AudioMaterial material = AudioMaterial::Concrete();
		material.transmission = { 0.0f, 0.0f, 0.0f };

		std::unique_ptr<AudioGeometry> wall;

		return Render(*audio, 3.5f, [&](float time)
			{
				const bool isBlocked = time >= 0.5f && time < back;

				if (blocker == Blocker::Distance)
					audio->TeleportListener(MakePose(0.0f, 0.0f, isBlocked ? -50.0f : 0.0f));
				else if (blocker == Blocker::Wall && isBlocked && wall == nullptr)
					wall = audio->CreateGeometry(MakeBox({ 0.1f, 10.0f, 10.0f }, { 1.5f, 0.0f, 0.0f }, material));
				else if (!isBlocked)
					wall.reset();
			});
	}

	// with faded ends, so the sound itself has no steps
	std::vector<float> MakeFadedTone()
	{
		std::vector<float> samples = MakeTone(200.0f, 0.8f, 0.3f);

		constexpr size_t fade = sampleRate / 100;

		for (size_t i = 0; i < fade; i++)
		{
			const float gain = static_cast<float>(i) / static_cast<float>(fade);

			samples[i] *= gain;
			samples[samples.size() - 1 - i] *= gain;
		}

		return samples;
	}
}

TEST_SUITE("Audio")
{
	TEST_CASE("Filters remove their side of the spectrum")
	{
		for (const bool isOnBus : { false, true })
		{
			CAPTURE(isOnBus);

			const auto level = [isOnBus](float frequency, std::shared_ptr<AudioEffect> effect)
				{
					return Amplitude(RenderEffect(MakeTone(frequency, 0.5f, 0.5f), effect, isOnBus), left, frequency, 0.1f, 0.4f) / 0.5f;
				};

			CHECK(level(100.0f, std::make_shared<AudioLowPassEffect>(1000.0f)) > 0.95f);
			CHECK(level(8000.0f, std::make_shared<AudioLowPassEffect>(1000.0f)) < 0.05f);
			CHECK(level(8000.0f, std::make_shared<AudioHighPassEffect>(1000.0f)) > 0.95f);
			CHECK(level(100.0f, std::make_shared<AudioHighPassEffect>(1000.0f)) < 0.05f);
		}
	}

	TEST_CASE("Echo repeats after its delay")
	{
		std::vector<float> impulse(256, 0.0f);
		impulse[0] = 0.8f;

		for (const bool isOnBus : { false, true })
		{
			CAPTURE(isOnBus);

			const Samples samples = RenderEffect(impulse, std::make_shared<AudioEchoEffect>(0.25f, 0.5f, 0.5f), isOnBus, 0.8f);

			constexpr size_t delay = sampleRate / 4;

			const size_t first = LoudestFrame(samples, delay / 2, delay * 3 / 2);
			const size_t second = LoudestFrame(samples, delay * 3 / 2, delay * 5 / 2);

			CHECK(std::fabs(static_cast<double>(first) - delay) <= 2.0);
			CHECK(std::fabs(static_cast<double>(second) - 2.0 * delay) <= 2.0);

			// half dry and half echo, which loses half with every repeat
			CHECK(samples[0] == doctest::Approx(0.4f).epsilon(0.05));
			CHECK(samples[first * 2] == doctest::Approx(0.4f).epsilon(0.1));
			CHECK(samples[second * 2] == doctest::Approx(0.2f).epsilon(0.1));
		}
	}

	TEST_CASE("Reverb has a tail which decays")
	{
		const std::vector<float> burst = MakeBurst(0.8f, 0.0f, 0.05f);

		for (const bool isOnBus : { false, true })
		{
			CAPTURE(isOnBus);

			const Samples dry = RenderEffect(burst, nullptr, isOnBus, 1.2f);
			const Samples wet = RenderEffect(burst, std::make_shared<AudioReverbEffect>(1.5f, 0.3f, 0.5f), isOnBus, 1.2f);

			CHECK(Rms(dry, 0.2f) < 0.000001f);
			CHECK(Rms(wet, 0.2f, 0.4f) > 0.001f);

			// 60 dB in 1.5 s make 24 dB in 0.6 s
			CHECK(Rms(wet, 0.8f, 1.0f) < Rms(wet, 0.2f, 0.4f) * 0.2f);
			CHECK(Rms(wet, 0.8f, 1.0f) > 0.0f);
		}
	}

	TEST_CASE("Compressor turns down loud sounds more than quiet ones")
	{
		for (const bool isOnBus : { false, true })
		{
			CAPTURE(isOnBus);

			const auto gain = [isOnBus](float amplitude)
				{
					const auto compressor = std::make_shared<AudioCompressorEffect>(-20.0f, 4.0f, 0.001f, 0.1f, 0.0f);

					return Amplitude(RenderEffect(MakeTone(500.0f, amplitude, 0.5f), compressor, isOnBus), left, 500.0f, 0.2f, 0.4f) / amplitude;
				};

			// -6 dB is 14 dB over the threshold, -26 dB is below it
			CHECK(gain(0.5f) < 0.5f);
			CHECK(gain(0.05f) > 0.98f);
		}
	}

	TEST_CASE("Distortion adds harmonics")
	{
		const std::vector<float> tone = MakeTone(500.0f, 0.5f, 0.5f);

		for (const bool isOnBus : { false, true })
		{
			CAPTURE(isOnBus);

			const Samples clean = RenderEffect(tone, nullptr, isOnBus);
			const Samples distorted = RenderEffect(tone, std::make_shared<AudioDistortionEffect>(5.0f, 1.0f), isOnBus);

			CHECK(Amplitude(clean, left, 1500.0f, 0.1f, 0.4f) < 0.001f);
			CHECK(Amplitude(distorted, left, 1500.0f, 0.1f, 0.4f) > Amplitude(distorted, left, 500.0f, 0.1f, 0.4f) * 0.1f);
		}
	}

	TEST_CASE("Disabled effects change nothing")
	{
		const std::vector<float> noise = MakeNoise(0.5f, 0.5f);

		const std::shared_ptr<AudioEffect> effects[] =
		{
			std::make_shared<AudioLowPassEffect>(500.0f),
			std::make_shared<AudioHighPassEffect>(5000.0f),
			std::make_shared<AudioEchoEffect>(0.1f, 0.5f, 0.5f),
			std::make_shared<AudioReverbEffect>(1.0f, 0.5f, 0.5f),
			std::make_shared<AudioCompressorEffect>(-40.0f, 10.0f, 0.001f, 0.1f, 0.0f),
			std::make_shared<AudioDistortionEffect>(10.0f, 1.0f)
		};

		const Samples dry = RenderEffect(noise);

		for (const std::shared_ptr<AudioEffect>& effect : effects)
		{
			CAPTURE(static_cast<int>(effect->GetType()));

			// each render destroys its chain, which frees the effect for the next one
			for (const bool isOnBus : { false, true })
			{
				CAPTURE(isOnBus);

				effect->SetEnabled(false);
				CHECK(MaxDifference(dry, RenderEffect(noise, effect, isOnBus)) < 0.000001f);

				effect->SetEnabled(true);
				CHECK(MaxDifference(dry, RenderEffect(noise, effect, isOnBus)) > 0.01f);
			}
		}
	}

	TEST_CASE("Effects belong to one chain and can be removed")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const auto effect = std::make_shared<AudioLowPassEffect>(500.0f);

		AudioSourceDescription description = NonSpatial();
		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(8000.0f, 0.5f, 1.0f)), description);
		source->Play();
		source->AddEffect(effect);

		CHECK_THROWS_AS(audio->GetMasterBus().AddEffect(effect), ErrorHandler::Exception);
		CHECK(Amplitude(Render(*audio, 0.2f), left, 8000.0f, 0.05f) < 0.05f);

		source->RemoveEffect(*effect);

		CHECK(Amplitude(Render(*audio, 0.2f), left, 8000.0f, 0.05f) > 0.45f);
		CHECK_THROWS_AS(source->RemoveEffect(*effect), ErrorHandler::Exception);
		CHECK_NOTHROW(audio->GetMasterBus().AddEffect(effect));
	}

	TEST_CASE("Echo and reverb of a source come from it, and are blocked with it")
	{
		for (const AudioOutputMode mode : { AudioOutputMode::Headphones, AudioOutputMode::Speakers })
		for (const bool isReverb : { false, true })
		{
			CAPTURE(static_cast<int>(mode));
			CAPTURE(isReverb);

			const auto makeEffect = [isReverb]() -> std::shared_ptr<AudioEffect>
				{
					if (isReverb)
						return std::make_shared<AudioReverbEffect>(3.0f, 0.3f, 0.5f);

					return std::make_shared<AudioEchoEffect>(1.0f, 0.7f, 0.5f);
				};

			const std::vector<float> burst = MakeNoise(0.5f, 0.3f);
			const Samples heard = RenderBlockedTail(mode, makeEffect(), Blocker::None, 0.0f, burst);

			// the tail has the direction of the source
			const auto difference = [&](float start, float end) { return 20.0f * std::log10(Rms(heard, right, start, end) / Rms(heard, left, start, end)); };

			CHECK(difference(0.05f, 0.25f) > 3.0f);
			CHECK(difference(1.05f, 1.25f) > 3.0f);

			if (!isReverb)
				CHECK(difference(1.05f, 1.25f) == doctest::Approx(difference(0.05f, 0.25f)).epsilon(0.1));

			const Samples tone = RenderBlockedTail(mode, makeEffect(), Blocker::None, 0.0f, MakeFadedTone());

			for (const Blocker blocker : { Blocker::Distance, Blocker::Wall })
			{
				CAPTURE(static_cast<int>(blocker));

				// there without the move, gone with it
				const Samples blocked = RenderBlockedTail(mode, makeEffect(), blocker, 10.0f, burst);
				CHECK(Rms(heard, 0.7f, 3.5f) > 0.001f);
				CHECK(Rms(blocked, 0.7f, 3.5f) < 0.00001f);

				// back while it rings: as it is by then, which is quieter than it was
				const Samples returned = RenderBlockedTail(mode, makeEffect(), blocker, 2.5f, burst);
				CHECK(Rms(returned, 0.7f, 2.45f) < 0.00001f);
				CHECK(std::fabs(Rms(returned, 2.7f, 3.5f) - Rms(heard, 2.7f, 3.5f)) <= Rms(heard, 2.7f, 3.5f) * 0.05f);
				CHECK(Rms(returned, 2.7f, 3.5f) < Rms(heard, 0.7f, 1.5f) * 0.8f);

				const Samples movedTone = RenderBlockedTail(mode, makeEffect(), blocker, 2.5f, MakeFadedTone());
				CHECK(BiggestStep(movedTone) <= BiggestStep(tone) * 1.2f);
			}
		}
	}

	TEST_CASE("A spatial one-shot with an echo lives until the echo is over")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeNoise(0.5f, 0.05f)), PlainSpatial(), MakePose(2.0f, 0.0f, 0.0f));
		source->AddEffect(std::make_shared<AudioEchoEffect>(0.2f, 0.3f, 0.5f));
		source->Play();

		const Samples samples = Render(*audio, 0.9f);
		const SteamAudioSource& backend = static_cast<const SteamAudioSource&>(*source);

		CHECK_FALSE(source->IsPlaying());
		CHECK_FALSE(backend.IsFinished());
		CHECK(Rms(samples, 0.6f, 0.65f) > 0.0001f);

		Render(*audio, 1.5f);
		CHECK(backend.IsFinished());

		// Stop cuts the echo
		source->Play();
		Render(*audio, 0.3f);
		source->Stop();
		Render(*audio, 0.05f);
		CHECK(Rms(Render(*audio, 0.5f)) == 0.0f);
	}

	TEST_CASE("A bus ducks while its trigger bus plays and recovers after hold and release")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::unique_ptr<AudioBus> music = audio->CreateBus("music");
		std::unique_ptr<AudioBus> voice = audio->CreateBus("voice");

		AudioSourceDescription musicDescription = NonSpatial();
		musicDescription.bus = music.get();
		musicDescription.isLooping = true;

		const std::unique_ptr<AudioSource> musicSource = audio->CreateSource(MakeClip(*audio, MakeTone(440.0f, 0.5f, 1.0f)), musicDescription);

		std::vector<float> triggerSamples(static_cast<size_t>(std::lround(0.2f * sampleRate)), 0.0f);
		const std::vector<float> triggerTone = MakeTone(2500.0f, 0.5f, 0.4f);
		triggerSamples.insert(triggerSamples.end(), triggerTone.begin(), triggerTone.end());

		AudioSourceDescription voiceDescription = NonSpatial();
		voiceDescription.bus = voice.get();

		const std::unique_ptr<AudioSource> voiceSource = audio->CreateSource(MakeClip(*audio, triggerSamples), voiceDescription);

		AudioDuckingDescription duck;
		duck.threshold = -24.0f;
		duck.reduction = 12.0f;
		duck.attack = 0.02f;
		duck.release = 0.15f;
		duck.hold = 0.15f;
		music->SetDucking(*voice, duck);

		musicSource->Play();
		voiceSource->Play();

		const Samples samples = Render(*audio, 1.5f);

		const float full = Amplitude(samples, left, 440.0f, 0.05f, 0.18f);
		const float ducked = Amplitude(samples, left, 440.0f, 0.35f, 0.55f);
		const float held = Amplitude(samples, left, 440.0f, 0.62f, 0.72f);
		const float recovered = Amplitude(samples, left, 440.0f, 1.2f, 1.45f);

		CHECK(full == doctest::Approx(0.5f).epsilon(0.05));
		CHECK(20.0f * std::log10(ducked / full) <= -8.0f);
		CHECK(held < full * 0.5f);
		CHECK(recovered > full * 0.85f);

		const std::unique_ptr<AudioSource> voiceTone = audio->CreateSource(MakeClip(*audio, MakeTone(2500.0f, 0.5f, 0.5f)), voiceDescription);

		// muted trigger bus outputs nothing, so it must not duck
		voice->SetMuted(true);
		Render(*audio, 0.05f);
		voiceTone->Play();
		const Samples muted = Render(*audio, 0.5f);
		CHECK(Amplitude(muted, left, 440.0f, 0.2f, 0.45f) > full * 0.9f);

		voice->SetMuted(false);
		music->RemoveDucking(*voice);
		voiceTone->Play();
		const Samples unhooked = Render(*audio, 0.5f);
		CHECK(Amplitude(unhooked, left, 440.0f, 0.2f, 0.45f) > full * 0.9f);

		CHECK_THROWS_AS(music->SetDucking(*music, duck), ErrorHandler::Exception);

		{
			AudioDuckingDescription bad = duck;
			bad.reduction = -1.0f;
			CHECK_THROWS_AS(music->SetDucking(*voice, bad), ErrorHandler::Exception);

			bad = duck;
			bad.attack = 0.0f;
			CHECK_THROWS_AS(music->SetDucking(*voice, bad), ErrorHandler::Exception);

			bad = duck;
			bad.release = 0.0f;
			CHECK_THROWS_AS(music->SetDucking(*voice, bad), ErrorHandler::Exception);

			bad = duck;
			bad.hold = -0.1f;
			CHECK_THROWS_AS(music->SetDucking(*voice, bad), ErrorHandler::Exception);
		}

		const std::unique_ptr<AudioSystem> otherAudio = CreateSystem();
		const std::unique_ptr<AudioBus> otherBus = otherAudio->CreateBus("other");
		CHECK_THROWS_AS(music->SetDucking(*otherBus, duck), ErrorHandler::Exception);

		// destroying the trigger bus while ducking is active must stay safe
		music->SetDucking(*voice, duck);
		voiceTone->Play();
		const Samples active = Render(*audio, 0.3f);
		CHECK(Amplitude(active, left, 440.0f, 0.2f, 0.3f) < full * 0.5f);

		voice.reset();
		CHECK_NOTHROW(Render(*audio, 0.3f));
	}

	TEST_CASE("Bus presets Underwater and Deafened muffle and attenuate smoothly")
	{
		std::vector<float> dual = MakeTone(150.0f, 0.4f, 0.6f);
		const std::vector<float> high = MakeTone(4000.0f, 0.4f, 0.6f);

		for (size_t i = 0; i < dual.size(); i++)
			dual[i] += high[i];

		const auto renderPreset = [&dual](AudioBusPreset preset)
			{
				const std::unique_ptr<AudioSystem> audio = CreateSystem();
				const std::unique_ptr<AudioBus> bus = audio->CreateBus("preset");
				bus->SetPreset(preset, 0.0f);
				CHECK(bus->GetPreset() == preset);

				AudioSourceDescription description = NonSpatial();
				description.bus = bus.get();

				const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, dual), description);
				source->Play();

				return Render(*audio, 0.6f);
			};

		const Samples none = renderPreset(AudioBusPreset::None);
		const Samples underwater = renderPreset(AudioBusPreset::Underwater);
		const Samples deafened = renderPreset(AudioBusPreset::Deafened);

		const float noneLow = Amplitude(none, left, 150.0f, 0.1f, 0.5f);
		const float noneHigh = Amplitude(none, left, 4000.0f, 0.1f, 0.5f);
		const float noneRms = Rms(none, 0.1f, 0.5f);

		const float underwaterLow = Amplitude(underwater, left, 150.0f, 0.1f, 0.5f);
		const float underwaterHigh = Amplitude(underwater, left, 4000.0f, 0.1f, 0.5f);
		const float underwaterRms = Rms(underwater, 0.1f, 0.5f);

		const float deafenedLow = Amplitude(deafened, left, 150.0f, 0.1f, 0.5f);
		const float deafenedHigh = Amplitude(deafened, left, 4000.0f, 0.1f, 0.5f);
		const float deafenedRms = Rms(deafened, 0.1f, 0.5f);

		CHECK(underwaterRms < noneRms);
		CHECK(underwaterRms > noneRms * 0.25f);
		CHECK(underwaterHigh / noneHigh < (underwaterLow / noneLow) * 0.1f);

		CHECK(deafenedRms < underwaterRms * 0.45f);
		CHECK(deafenedHigh / noneHigh < (deafenedLow / noneLow) * 0.1f);

		// smooth switching across presets on a faded 200 Hz tone
		std::vector<float> smooth = MakeTone(200.0f, 0.5f, 2.0f);
		constexpr size_t fade = sampleRate / 100;

		for (size_t i = 0; i < fade; i++)
		{
			const float gain = static_cast<float>(i) / static_cast<float>(fade);

			smooth[i] *= gain;
			smooth[smooth.size() - 1 - i] *= gain;
		}

		const Samples dry = [&smooth]()
			{
				const std::unique_ptr<AudioSystem> audio = CreateSystem();
				const std::unique_ptr<AudioBus> bus = audio->CreateBus("preset");

				AudioSourceDescription description = NonSpatial();
				description.bus = bus.get();

				const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, smooth), description);
				source->Play();

				return Render(*audio, 1.5f);
			}();

		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::unique_ptr<AudioBus> bus = audio->CreateBus("preset");

		AudioSourceDescription description = NonSpatial();
		description.bus = bus.get();

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, smooth), description);
		source->Play();

		unsigned int stage = 0;

		const Samples switched = Render(*audio, 1.5f, [&](float time)
			{
				if (time >= 0.2f && stage == 0)
				{
					bus->SetPreset(AudioBusPreset::Underwater, 0.1f);
					CHECK(bus->GetPreset() == AudioBusPreset::Underwater);
					stage = 1;
				}
				else if (time >= 0.5f && stage == 1)
				{
					bus->SetPreset(AudioBusPreset::Deafened, 0.1f);
					CHECK(bus->GetPreset() == AudioBusPreset::Deafened);
					stage = 2;
				}
				else if (time >= 0.8f && stage == 2)
				{
					bus->SetPreset(AudioBusPreset::None, 0.1f);
					CHECK(bus->GetPreset() == AudioBusPreset::None);
					stage = 3;
				}
			});

		CHECK(BiggestStep(switched) < 0.1f);
		CHECK(MaxDifference(Part(switched, 1.0f, 1.4f), Part(dry, 1.0f, 1.4f)) < 0.001f);
		CHECK_THROWS_AS(bus->SetPreset(AudioBusPreset::Underwater, -0.1f), ErrorHandler::Exception);
	}
}
