// loading, playback, mixing and lifetime of audio objects
#include "AudioTestTools.h"

#include <doctest/doctest.h>

#include <chrono>
#include <fstream>
#include <limits>
#include <thread>

using namespace AudioTestTools;

namespace
{
	// biggest step between two samples of a tone
	float ToneStep(float frequency, float amplitude)
	{
		return 2.0f * amplitude * std::sin(3.14159265f * frequency / static_cast<float>(sampleRate));
	}

	// every sample tells which position of the clip it is
	std::vector<float> MakeRamp(float duration)
	{
		std::vector<float> samples(static_cast<size_t>(duration * static_cast<float>(sampleRate)));

		for (size_t i = 0; i < samples.size(); i++)
			samples[i] = 0.9f * static_cast<float>(i) / static_cast<float>(samples.size());

		return samples;
	}

	// position in the ramp, in frames
	double RampPosition(float sample, size_t rampLength)
	{
		return static_cast<double>(sample) / 0.9 * static_cast<double>(rampLength);
	}

	Samples RenderScript(AudioSystem& audio)
	{
		AudioSourceDescription description;
		description.isLooping = true;

		const std::shared_ptr<AudioClip> noise = MakeClip(audio, MakeNoise(0.5f, 0.3f));
		const std::shared_ptr<AudioClip> tone = MakeClip(audio, MakeTone(440.0f, 0.5f, 0.5f));

		const std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(audio, AudioMaterial::Concrete());

		const std::unique_ptr<AudioSource> first = audio.CreateSource(noise, description, MakePose(2.0f, 0.0f, 3.0f));
		const std::unique_ptr<AudioSource> second = audio.CreateSource(tone, description, MakePose(-1.0f, 0.5f, 2.0f));

		first->Play();
		second->Play();

		return Render(audio, 0.4f, [&](float time)
			{
				first->SetPose(MakePose(2.0f - time * 5.0f, 0.0f, 3.0f));
				second->SetVolume(1.0f - time);
			});
	}
}

TEST_SUITE("Audio")
{
	TEST_CASE("Silence without sources")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		const Samples samples = Render(*audio, 0.2f);

		CHECK(Peak(samples) == 0.0f);
		CHECK(audio->GetPlayingSourceCount() == 0);
	}

	TEST_CASE("Two systems with the same script give the same samples")
	{
		const std::unique_ptr<AudioSystem> first = CreateSystem();
		const Samples firstSamples = RenderScript(*first);

		// the second system is created in another second, so a random seed taken from the time would show
		std::this_thread::sleep_for(std::chrono::milliseconds(1100));

		const std::unique_ptr<AudioSystem> second = CreateSystem();
		const Samples secondSamples = RenderScript(*second);

		CHECK(Rms(firstSamples) > 0.01f);
		CHECK(MaxDifference(firstSamples, secondSamples) < 1.0e-6f);
	}

	TEST_CASE("Files are loaded with their properties")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		// values taken from the headers of the files
		const auto check = [&](const char* file, unsigned int channelCount, float minimumDuration, float maximumDuration)
			{
				for (const AudioLoadMode mode : { AudioLoadMode::Decode, AudioLoadMode::Stream })
				{
					CAPTURE(file);
					CAPTURE(static_cast<int>(mode));

					const std::shared_ptr<AudioClip> clip = audio->LoadClip(GetAssetPath(std::string("Audio/") + file), mode);

					CHECK(clip->GetChannelCount() == channelCount);
					CHECK(clip->GetSampleRate() == 48000);
					CHECK(clip->GetDuration() >= minimumDuration);
					CHECK(clip->GetDuration() <= maximumDuration);
				}
			};

		check("Clap.wav", 1, 0.2499f, 0.2501f);
		check("Melody.wav", 2, 3.999f, 4.001f);
		check("Melody.flac", 2, 3.999f, 4.001f);
		check("Melody.mp3", 2, 3.999f, 4.1f); // encoders pad MP3
	}

	TEST_CASE("Missing and undecodable files throw")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		CHECK_THROWS_AS(audio->LoadClip(GetAssetPath("Audio/NoSuchFile.wav")), ErrorHandler::Exception);

		const std::filesystem::path path = std::filesystem::temp_directory_path() / "TeleiosTestBroken.wav";

		{
			std::ofstream file(path, std::ios::binary);
			file << "this is not a sound file, only some text which is long enough to hold a header";
		}

		CHECK_THROWS_AS(audio->LoadClip(path.string(), AudioLoadMode::Decode), ErrorHandler::Exception);
		CHECK_THROWS_AS(audio->LoadClip(path.string(), AudioLoadMode::Stream), ErrorHandler::Exception);

		std::filesystem::remove(path);
	}

	TEST_CASE("Decoded and streamed files sound the same")
	{
		for (const char* file : { "Audio/Melody.wav", "Audio/Melody.flac", "Audio/Melody.mp3" })
		{
			CAPTURE(file);

			const auto render = [file](AudioLoadMode mode)
				{
					const std::unique_ptr<AudioSystem> audio = CreateSystem();
					const std::unique_ptr<AudioSource> source = audio->CreateSource(audio->LoadClip(GetAssetPath(file), mode), NonSpatial());
					source->Play();

					// longer than one page of a stream
					return Render(*audio, 2.5f);
				};

			const Samples decoded = render(AudioLoadMode::Decode);
			const Samples streamed = render(AudioLoadMode::Stream);

			CHECK(Rms(decoded) > 0.01f);
			CHECK(MaxDifference(decoded, streamed) < 0.001f);
		}
	}

	TEST_CASE("Non spatial source plays the clip unchanged, volume scales it")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::vector<float> noise = MakeNoise(0.5f, 0.5f);
		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, noise);

		for (const float volume : { 1.0f, 0.5f, 0.25f })
		{
			CAPTURE(volume);

			AudioSourceDescription description = NonSpatial();
			description.volume = volume;

			const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, description);
			source->Play();

			const Samples samples = Render(*audio, 0.2f);
			float error = 0.0f;

			for (size_t frame = 0; frame < samples.size() / 2; frame++)
				for (unsigned int channel = 0; channel < 2; channel++)
					error = std::max(error, std::fabs(samples[frame * 2 + channel] - noise[frame] * volume));

			CHECK(error < 0.0001f);
		}
	}

	TEST_CASE("Stereo clips keep their channels")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		const std::vector<float> first = MakeTone(400.0f, 0.5f, 0.5f);
		const std::vector<float> second = MakeTone(1000.0f, 0.3f, 0.5f);

		std::vector<float> stereo;

		for (size_t i = 0; i < first.size(); i++)
			stereo.insert(stereo.end(), { first[i], second[i] });

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, stereo, 2), NonSpatial());
		source->Play();

		const Samples samples = Render(*audio, 0.2f);

		CHECK(Amplitude(samples, left, 400.0f) == doctest::Approx(0.5f).epsilon(0.02));
		CHECK(Amplitude(samples, right, 1000.0f) == doctest::Approx(0.3f).epsilon(0.02));
		CHECK(Amplitude(samples, left, 1000.0f) < 0.01f);
		CHECK(Amplitude(samples, right, 400.0f) < 0.01f);
	}

	TEST_CASE("Clips are resampled to the rate of the system")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		const std::shared_ptr<AudioClip> clip = audio->CreateClip(MakeTone(500.0f, 0.5f, 0.5f, 24000), 1, 24000);

		CHECK(clip->GetSampleRate() == 24000);
		CHECK(clip->GetDuration() == doctest::Approx(0.5f).epsilon(0.001));

		const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, NonSpatial());
		source->Play();

		const Samples samples = Render(*audio, 0.4f);

		CHECK(Amplitude(samples, left, 500.0f, 0.05f) > 0.45f);
	}

	TEST_CASE("Muted and nested buses multiply")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		const std::unique_ptr<AudioBus> outer = audio->CreateBus("outer");
		const std::unique_ptr<AudioBus> inner = audio->CreateBus("inner", outer.get());

		AudioSourceDescription description = NonSpatial();
		description.isLooping = true;
		description.bus = inner.get();

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(440.0f, 0.8f, 1.0f)), description);

		outer->SetVolume(0.5f);
		inner->SetVolume(0.5f);
		source->Play();

		const auto level = [&]() { return Amplitude(Render(*audio, 0.2f), left, 440.0f, 0.05f); };

		CHECK(level() == doctest::Approx(0.2f).epsilon(0.02));

		outer->SetMuted(true);
		CHECK(outer->IsMuted());
		CHECK(level() < 0.001f);

		outer->SetMuted(false);
		inner->SetMuted(true);
		CHECK(level() < 0.001f);

		inner->SetMuted(false);
		audio->GetMasterBus().SetVolume(0.5f);
		CHECK(level() == doctest::Approx(0.1f).epsilon(0.02));
	}

	TEST_CASE("Looping continues and other sounds end")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::vector<float> noise = MakeNoise(0.5f, 0.1f);
		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, noise);

		SUBCASE("looping")
		{
			AudioSourceDescription description = NonSpatial();
			description.isLooping = true;

			const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, description);
			source->Play();

			const Samples samples = Render(*audio, 0.5f);
			float error = 0.0f;

			for (size_t frame = 0; frame < samples.size() / 2; frame++)
				error = std::max(error, std::fabs(samples[frame * 2] - noise[frame % noise.size()]));

			CHECK(error < 0.0001f);
			CHECK(source->IsPlaying());
			CHECK(audio->GetPlayingSourceCount() == 1);
		}

		SUBCASE("not looping")
		{
			const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, NonSpatial());

			CHECK_FALSE(source->IsPlaying());

			source->Play();
			CHECK(source->IsPlaying());

			const Samples samples = Render(*audio, 0.5f);

			CHECK(Rms(samples, 0.0f, 0.09f) > 0.1f);
			CHECK(Rms(samples, 0.12f) < 0.000001f);
			CHECK_FALSE(source->IsPlaying());
			CHECK(audio->GetPlayingSourceCount() == 0);

			// Play starts an ended sound again
			source->Play();
			CHECK(Rms(Render(*audio, 0.05f)) > 0.1f);
		}

		SUBCASE("one shot")
		{
			audio->PlayOneShot(clip, NonSpatial());

			CHECK(audio->GetPlayingSourceCount() == 1);
			CHECK(Rms(Render(*audio, 0.08f)) > 0.1f);

			const Samples rest = Render(*audio, 0.4f);

			CHECK(Rms(rest, 0.1f) < 0.000001f);
			CHECK(audio->GetPlayingSourceCount() == 0);
		}
	}

	TEST_CASE("Pause keeps the position and Stop rewinds")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::vector<float> ramp = MakeRamp(2.0f);
		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, ramp), NonSpatial());

		source->Play();
		const Samples beforePause = Render(*audio, 0.2f);
		const size_t playedFrames = beforePause.size() / 2;

		source->Pause();
		CHECK_FALSE(source->IsPlaying());

		const Samples paused = Render(*audio, 0.5f);
		CHECK(Rms(paused, 2.0f * blockTime) < 0.000001f);

		source->Play();
		const Samples resumed = Render(*audio, 0.1f);

		// the first block is faded in, the one after it has to continue where the sound was paused
		const size_t frame = 2 * frameSize;
		const double position = RampPosition(resumed[frame * 2], ramp.size()) - static_cast<double>(frame);

		CHECK(position >= static_cast<double>(playedFrames) - 2.0);
		CHECK(position <= static_cast<double>(playedFrames + 2 * frameSize));

		source->Stop();
		CHECK_FALSE(source->IsPlaying());
		Render(*audio, 0.1f);

		source->Play();
		const Samples restarted = Render(*audio, 0.1f);

		CHECK(RampPosition(restarted[frame * 2], ramp.size()) == doctest::Approx(static_cast<double>(frame)).epsilon(0.01));
	}

	TEST_CASE("Loud input is limited")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		AudioSourceDescription description = NonSpatial();
		description.volume = 4.0f;

		const std::unique_ptr<AudioSource> first = audio->CreateSource(MakeClip(*audio, MakeNoise(1.0f, 0.5f)), description);
		const std::unique_ptr<AudioSource> second = audio->CreateSource(MakeClip(*audio, MakeTone(200.0f, 1.0f, 0.5f)), description);
		first->Play();
		second->Play();

		const Samples samples = Render(*audio, 0.3f);

		CHECK(Peak(samples) <= 1.0f);
		CHECK(Rms(samples) > 0.1f);
	}

	TEST_CASE("Pitch changes the frequency")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		AudioSourceDescription description = NonSpatial();
		description.pitch = 2.0f;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(500.0f, 0.5f, 1.0f)), description);
		source->Play();

		const Samples samples = Render(*audio, 0.3f);

		CHECK(PeakFrequency(samples, left, 300.0f, 1500.0f, 0.05f, 0.3f) == doctest::Approx(1000.0f).epsilon(0.005));

		// the clip is used up twice as fast
		Render(*audio, 0.3f);
		CHECK_FALSE(source->IsPlaying());
	}

	TEST_CASE("Changes of playback make no clicks")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		constexpr float frequency = 440.0f;
		constexpr float amplitude = 0.5f;

		AudioSourceDescription description = NonSpatial();
		description.isLooping = true;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(MakeClip(*audio, MakeTone(frequency, amplitude, 1.0f)), description);
		source->Play();

		// a little more than the plain tone, a jump would be many times that
		const float limit = ToneStep(frequency, amplitude) * 1.25f;

		Samples samples = Render(*audio, 0.1f);

		SUBCASE("fade")
		{
			source->FadeTo(0.0f, 0.5f);
			CHECK(source->GetVolume() == 0.0f);

			const Samples faded = Render(*audio, 0.7f);

			// half of the way there half of the volume is left
			CHECK(Amplitude(faded, left, frequency, 0.2f, 0.3f) == doctest::Approx(amplitude * 0.5f).epsilon(0.15));
			CHECK(Rms(faded, 0.55f) < 0.0001f);

			Append(samples, faded);
		}

		SUBCASE("volume")
		{
			source->SetVolume(0.1f);
			Append(samples, Render(*audio, 0.1f));

			source->SetVolume(1.0f);
			Append(samples, Render(*audio, 0.1f));
		}

		SUBCASE("pause and resume")
		{
			source->Pause();
			Append(samples, Render(*audio, 0.1f));

			source->Play();
			Append(samples, Render(*audio, 0.1f));
		}

		SUBCASE("stop")
		{
			source->Stop();
			Append(samples, Render(*audio, 0.1f));

			CHECK(Rms(samples, 0.15f) < 0.000001f);
		}

		SUBCASE("bus mute")
		{
			audio->GetMasterBus().SetMuted(true);
			Append(samples, Render(*audio, 0.1f));

			audio->GetMasterBus().SetMuted(false);
			Append(samples, Render(*audio, 0.1f));
		}

		CHECK(BiggestStep(samples) <= limit);
	}

	TEST_CASE("Objects which outlive their system")
	{
		std::unique_ptr<AudioSystem> audio = CreateSystem();

		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeTone(440.0f, 0.5f, 0.5f));
		const std::unique_ptr<AudioBus> bus = audio->CreateBus("bus");

		AudioSourceDescription description;
		description.bus = bus.get();

		const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, description);
		const std::unique_ptr<AudioGeometry> geometry = audio->CreateGeometry(MakeBox({ 1.0f, 1.0f, 0.1f }, { 0.0f, 0.0f, 2.0f }, AudioMaterial::Generic(), true));

		source->Play();
		Render(*audio, 0.05f);

		audio.reset();

		CHECK_THROWS_AS(source->Play(), ErrorHandler::Exception);
		CHECK_THROWS_AS(source->IsPlaying(), ErrorHandler::Exception);
		CHECK_THROWS_AS(source->SetPose({}), ErrorHandler::Exception);
		CHECK_THROWS_AS(bus->SetVolume(1.0f), ErrorHandler::Exception);
		CHECK_THROWS_AS(bus->GetName(), ErrorHandler::Exception);
		CHECK_THROWS_AS(geometry->SetPose({}), ErrorHandler::Exception);

		CHECK(clip->GetChannelCount() == 1);
		CHECK(clip->GetDuration() == doctest::Approx(0.5f));

		// destroyed at the end of the test, which has to be safe
	}

	TEST_CASE("Sources and buses of a destroyed bus move to the master bus")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();

		std::unique_ptr<AudioBus> bus = audio->CreateBus("parent");
		const std::unique_ptr<AudioBus> child = audio->CreateBus("child", bus.get());
		bus->SetVolume(0.25f);

		AudioSourceDescription description = NonSpatial();
		description.isLooping = true;
		description.bus = bus.get();

		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeTone(440.0f, 0.4f, 1.0f));
		const std::unique_ptr<AudioSource> direct = audio->CreateSource(clip, description);

		description.bus = child.get();
		const std::unique_ptr<AudioSource> nested = audio->CreateSource(clip, description);

		direct->Play();
		nested->Play();

		CHECK(Amplitude(Render(*audio, 0.2f), left, 440.0f, 0.05f) == doctest::Approx(0.2f).epsilon(0.02));

		bus.reset();

		CHECK(Amplitude(Render(*audio, 0.2f), left, 440.0f, 0.05f) == doctest::Approx(0.8f).epsilon(0.02));
	}

	TEST_CASE("Invalid arguments throw")
	{
		const std::unique_ptr<AudioSystem> audio = CreateSystem();
		const std::unique_ptr<AudioSystem> other = CreateSystem();
		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeTone(440.0f, 0.5f, 0.1f));
		const std::vector<float> three = { 0.0f, 0.0f, 0.0f };

		CHECK_THROWS_AS(audio->CreateClip({}, 1, sampleRate), ErrorHandler::Exception);
		CHECK_THROWS_AS(audio->CreateClip(three, 0, sampleRate), ErrorHandler::Exception);
		CHECK_THROWS_AS(audio->CreateClip(three, 2, sampleRate), ErrorHandler::Exception);
		CHECK_THROWS_AS(audio->CreateSource(nullptr), ErrorHandler::Exception);

		AudioSourceDescription description;
		description.minDistance = 0.0f;
		CHECK_THROWS_AS(audio->CreateSource(clip, description), ErrorHandler::Exception);

		description = {};
		description.volume = -1.0f;
		CHECK_THROWS_AS(audio->CreateSource(clip, description), ErrorHandler::Exception);

		description = {};
		description.isLooping = true;
		CHECK_THROWS_AS(audio->PlayOneShot(clip, description), ErrorHandler::Exception);

		const std::unique_ptr<AudioBus> otherBus = other->CreateBus("other");
		description = {};
		description.bus = otherBus.get();
		CHECK_THROWS_AS(audio->CreateSource(clip, description), ErrorHandler::Exception);

		const float nan = std::numeric_limits<float>::quiet_NaN();
		CHECK_THROWS_AS(audio->SetListener(MakePose(nan, 0.0f, 0.0f)), ErrorHandler::Exception);
		CHECK_THROWS_AS(audio->Update(-1.0f), ErrorHandler::Exception);
		CHECK_THROWS_AS(AudioEchoEffect(3.0f, 0.5f, 0.5f), ErrorHandler::Exception);

		AudioSystemOptions options = GetOptions();
		options.SetFrameSize(16);
		CHECK_THROWS_AS(AudioSystem::Create(options), ErrorHandler::Exception);

		// none of the failures may have left something behind
		CHECK(audio->GetPlayingSourceCount() == 0);
		CHECK(Peak(Render(*audio, 0.05f)) == 0.0f);
	}

	TEST_CASE("Online system runs with or without a sound device")
	{
		AudioSystemOptions options = GetOptions();
		options.SetOffline(false);

		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
		audio->GetMasterBus().SetVolume(0.0f);

		// rendering by hand is for offline systems
		std::vector<float> buffer(frameSize * 2);
		CHECK_THROWS_AS(audio->Render(buffer), ErrorHandler::Exception);

		const std::shared_ptr<AudioClip> clip = MakeClip(*audio, MakeNoise(0.5f, 0.2f));

		AudioSourceDescription description;
		description.volume = 0.0f;
		description.isLooping = true;

		std::vector<std::unique_ptr<AudioGeometry>> room = MakeRoom(*audio, AudioMaterial::Wood());

		const std::unique_ptr<AudioSource> source = audio->CreateSource(clip, description, MakePose(1.0f, 0.0f, 2.0f));
		source->Play();

		std::vector<std::unique_ptr<AudioSource>> sources;

		const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);

		for (unsigned int i = 0; std::chrono::steady_clock::now() < end; i++)
		{
			sources.push_back(audio->CreateSource(clip, description, MakePose(-1.0f, 0.0f, 1.0f)));
			sources.back()->Play();

			if (sources.size() > 4)
				sources.erase(sources.begin());

			const std::unique_ptr<AudioGeometry> wall = audio->CreateGeometry(MakeBox({ 1.0f, 1.0f, 0.1f }, { 0.0f, 0.0f, 1.0f }, AudioMaterial::Brick(), i % 2 == 0));

			audio->Update(0.005f);
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}

		CHECK(source->IsPlaying());
		CHECK(audio->GetPlayingSourceCount() == sources.size() + 1);
	}

	TEST_CASE("Streams loop and rewind like decoded clips")
	{
		// a file shorter than one page of a stream, 16 bit mono
		const std::filesystem::path shortPath = std::filesystem::temp_directory_path() / "TeleiosTestShort.wav";

		{
			const std::vector<float> noise = MakeNoise(0.5f, 0.1f);
			const std::uint32_t dataSize = static_cast<std::uint32_t>(noise.size() * sizeof(std::int16_t));

			std::ofstream file(shortPath, std::ios::binary);

			const auto write = [&file](std::uint32_t value, unsigned int size) { file.write(reinterpret_cast<const char*>(&value), size); };

			file << "RIFF";
			write(36 + dataSize, 4);
			file << "WAVEfmt ";
			write(16, 4);
			write(1, 2); // PCM
			write(1, 2); // channels
			write(sampleRate, 4);
			write(sampleRate * 2, 4);
			write(2, 2);
			write(16, 2);
			file << "data";
			write(dataSize, 4);

			for (const float sample : noise)
				write(static_cast<std::uint16_t>(static_cast<std::int16_t>(sample * 32767.0f)), 2);
		}

		struct File
		{
			std::string path;
			float duration;
		};

		for (const File& file : { File{ shortPath.string(), 0.1f }, File{ GetAssetPath("Audio/Melody.wav"), 4.0f }, File{ GetAssetPath("Audio/Melody.flac"), 4.0f } })
		{
			CAPTURE(file.path);

			const std::unique_ptr<AudioSystem> audio = CreateSystem();

			AudioSourceDescription description = NonSpatial();
			description.isLooping = true;

			const std::unique_ptr<AudioSource> decoded = audio->CreateSource(audio->LoadClip(file.path, AudioLoadMode::Decode), description);
			const std::unique_ptr<AudioSource> streamed = audio->CreateSource(audio->LoadClip(file.path, AudioLoadMode::Stream), description);

			// past the end of the file
			const float length = file.duration + 1.0f;

			decoded->Play();
			const Samples expected = Render(*audio, length);
			decoded->Stop();
			Render(*audio, 0.1f);

			streamed->Play();
			const Samples looped = Render(*audio, length);

			CHECK(streamed->IsPlaying());
			CHECK(Rms(looped, file.duration) > 0.01f);
			CHECK(MaxDifference(expected, looped) < 0.001f);

			streamed->Stop();
			Render(*audio, 0.1f);
			streamed->Play();

			const Samples restarted = Render(*audio, length);
			CHECK(MaxDifference(expected, restarted) < 0.001f);

			// without looping it ends, and Play starts it from the beginning again
			streamed->SetLooping(false);
			streamed->Stop();
			Render(*audio, 0.1f);
			streamed->Play();

			const Samples once = Render(*audio, length);
			CHECK_FALSE(streamed->IsPlaying());
			CHECK(Rms(once, file.duration + 0.05f) < 0.000001f);

			streamed->Play();
			const Samples again = Render(*audio, length);
			CHECK(MaxDifference(once, again) < 0.001f);

			// looping changed before the first Play counts from the start
			AudioSourceDescription onceDescription = NonSpatial();
			const std::shared_ptr<AudioClip> clip = audio->LoadClip(file.path, AudioLoadMode::Stream);

			const std::unique_ptr<AudioSource> turnedOff = audio->CreateSource(clip, description);
			turnedOff->SetLooping(false);
			turnedOff->Play();
			CHECK(MaxDifference(once, Render(*audio, length)) < 0.001f);
			CHECK_FALSE(turnedOff->IsPlaying());

			const std::unique_ptr<AudioSource> turnedOn = audio->CreateSource(clip, onceDescription);
			turnedOn->SetLooping(true);
			turnedOn->Play();
			CHECK(MaxDifference(expected, Render(*audio, length)) < 0.001f);
			CHECK(turnedOn->IsPlaying());
		}

		std::filesystem::remove(shortPath);
	}
}
