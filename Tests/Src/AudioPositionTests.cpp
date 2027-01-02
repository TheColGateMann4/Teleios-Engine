// positions of sources, the pause of the system, and how scene files keep both going
#include "TestApplication.h"

#include "Assets/AssetLibrary.h"
#include "Error/ErrorHandler.h"
#include "Scene/ComponentAccess.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneFragment.h"
#include "Scene/Components/AudioSourceComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <limits>
#include <thread>

using namespace AudioTestTools;

namespace
{
	const std::string melody = "Assets/Audio/Melody.wav"; // 4 s, stereo, 48 kHz
	const std::string clap = "Assets/Audio/Clap.wav"; // 0.25 s

	// a scene with its own audio system, whose rate can differ from that of the files
	struct World
	{
		explicit World(unsigned int rate_ = sampleRate)
			:
			rate(rate_)
		{
			AudioSystemOptions options = GetOptions();
			options.SetSampleRate(rate);

			audio = AudioSystem::Create(options);
		}

		AudioSource& Add(const std::string& name, const std::string& path, AudioLoadMode mode, bool isLooping, float pitch = 1.0f)
		{
			AudioSourceDescription description = NonSpatial();
			description.isLooping = isLooping;
			description.pitch = pitch;

			return *scene.AddAudioSource(scene.CreateEntity(name), *audio, audio->LoadClip(path, mode), description).source;
		}

		AudioSource& Get(const std::string& name)
		{
			const Entity entity = scene.FindEntity(name);
			REQUIRE_FALSE(entity.IsNull());

			return *scene.GetRegistry().Get<AudioSourceComponent>(entity).source;
		}

		Samples Run(unsigned int blockCount)
		{
			Samples samples(static_cast<size_t>(blockCount) * frameSize * 2, 0.0f);

			for (size_t block = 0; block < blockCount; block++)
			{
				scene.UpdateHeadless();
				scene.UpdateAudio(*audio, static_cast<float>(frameSize) / static_cast<float>(rate));
				audio->Render(std::span<float>(samples).subspan(block * frameSize * 2, frameSize * 2));
			}

			return samples;
		}

		SceneLoadContext Context() const
		{
			return { nullptr, nullptr, audio.get() };
		}

		std::vector<std::byte> Save() const
		{
			const SceneSaveResult result = SceneFile::Save(scene);

			for (const std::string& issue : result.issues)
				MESSAGE(issue);

			CHECK(result.issues.empty());

			return result.data;
		}

		void Load(const std::vector<std::byte>& data)
		{
			const SceneLoadResult result = SceneFile::Load(scene, data, Context());

			for (const std::string& issue : result.issues)
				MESSAGE(issue);

			CHECK(result.issues.empty());
		}

		unsigned int rate;
		std::unique_ptr<AudioSystem> audio;
		Scene scene;
	};

	bool Contains(const std::vector<std::byte>& data, std::string_view text)
	{
		const std::string_view all(reinterpret_cast<const char*>(data.data()), data.size());

		return all.find(text) != std::string_view::npos;
	}

	// replaces the one place where the value is
	std::vector<std::byte> Patch(std::vector<std::byte> data, double from, double to)
	{
		const auto pattern = std::bit_cast<std::array<std::byte, sizeof(double)>>(from);
		const auto found = std::search(data.begin(), data.end(), pattern.begin(), pattern.end());
		REQUIRE(found != data.end());

		const auto replacement = std::bit_cast<std::array<std::byte, sizeof(double)>>(to);
		std::ranges::copy(replacement, found);

		return data;
	}

	double Advanced(unsigned int blockCount, float pitch, unsigned int rate = sampleRate)
	{
		return static_cast<double>(blockCount) * frameSize * pitch / rate;
	}

	std::vector<float> MakeRamp(size_t frameCount)
	{
		std::vector<float> samples(frameCount);

		for (size_t i = 0; i < frameCount; i++)
			samples[i] = 0.9f * static_cast<float>(i) / static_cast<float>(frameCount);

		return samples;
	}

	// the biggest difference, where each stretch of a tenth of a second may be a frame earlier or later
	float DifferenceWithinAFrame(const Samples& expected, const Samples& samples)
	{
		constexpr size_t stretch = 4800;
		float worst = 0.0f;

		for (size_t first = 1; first + stretch + 1 < expected.size() / 2; first += stretch)
		{
			float best = std::numeric_limits<float>::max();

			for (const int shift : { -1, 0, 1 })
			{
				float difference = 0.0f;

				for (size_t i = first * 2; i < (first + stretch) * 2; i++)
					difference = std::max(difference, std::fabs(expected[i] - samples[i + shift * 2]));

				best = std::min(best, difference);
			}

			worst = std::max(worst, best);
		}

		return worst;
	}
}

TEST_SUITE("AudioPosition")
{
	TEST_CASE("The position is that of what is heard")
	{
		World world;

		const std::shared_ptr<AudioClip> clip = MakeClip(*world.audio, MakeRamp(sampleRate));
		const std::unique_ptr<AudioSource> source = world.audio->CreateSource(clip, NonSpatial());

		CHECK(source->GetPosition() == 0.0);

		// exactly what was set, without anything being processed, and while it is paused
		source->SetPosition(0.123456789);
		CHECK(source->GetPosition() == 0.123456789);
		world.Run(4);
		CHECK(source->GetPosition() == 0.123456789);

		source->Play();
		const Samples samples = world.Run(4);

		// it was ready without playing, so the first block fades in
		CHECK(samples[frameSize * 2] == doctest::Approx(0.9 * (0.123456789 + Advanced(1, 1.0f))).epsilon(0.001));
		CHECK(source->GetPosition() == doctest::Approx(0.123456789 + Advanced(4, 1.0f)).epsilon(0.00001));

		// what comes next is what the position says
		const double position = source->GetPosition();
		CHECK(world.Run(1)[0] == doctest::Approx(0.9 * position).epsilon(0.0001));

		source->Pause();
		world.Run(2);
		const double paused = source->GetPosition();
		world.Run(8);
		CHECK(source->GetPosition() == paused);
		CHECK_FALSE(source->IsPlaying());

		source->Stop();
		CHECK(source->GetPosition() == 0.0);

		// the last call wins
		source->SetPosition(0.5);
		source->Stop();
		CHECK(source->GetPosition() == 0.0);
		source->Stop();
		source->SetPosition(0.5);
		CHECK(source->GetPosition() == 0.5);
		source->Play();
		CHECK(world.Run(1)[0] > 0.0f);
		CHECK(source->GetPosition() == doctest::Approx(0.5 + Advanced(1, 1.0f)));

		CHECK_THROWS_AS(source->SetPosition(-1.0), ErrorHandler::Exception);
		CHECK_THROWS_AS(source->SetPosition(std::numeric_limits<double>::quiet_NaN()), ErrorHandler::Exception);
		CHECK_THROWS_AS(source->SetPosition(std::numeric_limits<double>::infinity()), ErrorHandler::Exception);
	}

	TEST_CASE("Ended sources and positions past the end")
	{
		World world;

		const std::shared_ptr<AudioClip> clip = MakeClip(*world.audio, MakeRamp(sampleRate / 10));
		const std::unique_ptr<AudioSource> source = world.audio->CreateSource(clip, NonSpatial());
		const double length = static_cast<double>(sampleRate / 10) / sampleRate;

		source->Play();
		world.Run(20);
		CHECK_FALSE(source->IsPlaying());
		CHECK(source->GetPosition() == length);

		// it does not start again by being set, Play goes on from there
		source->SetPosition(0.05);
		CHECK_FALSE(source->IsPlaying());
		CHECK(Peak(world.Run(2)) == 0.0f);
		CHECK(source->GetPosition() == 0.05);

		source->Play();
		CHECK(world.Run(2)[frameSize * 2] > 0.4f);

		// past the end is the end, from where Play starts at the beginning
		source->Stop();
		world.Run(2);
		source->SetPosition(1000.0);
		CHECK(source->GetPosition() == length);
		source->Play();
		CHECK(source->GetPosition() == 0.0);
		CHECK(Peak(world.Run(2)) > 0.01f);
		CHECK(source->IsPlaying());

		// a playing one which is set there ends
		source->SetPosition(length);
		world.Run(3);
		CHECK_FALSE(source->IsPlaying());
		CHECK(source->GetPosition() == length);

		// a loop wraps
		source->SetLooping(true);
		source->SetPosition(length * 5.25);
		CHECK(source->GetPosition() == doctest::Approx(length * 0.25));

		source->Play();
		world.Run(40);
		CHECK(source->GetPosition() >= 0.0);
		CHECK(source->GetPosition() < length);
		CHECK(source->GetPosition() == doctest::Approx(std::fmod(length * 0.25 + Advanced(40, 1.0f), length)).epsilon(0.0001));
	}

	TEST_CASE("Setting the position of a heard sound does not click")
	{
		World world;

		const std::shared_ptr<AudioClip> clip = MakeClip(*world.audio, MakeTone(220.0f, 0.5f, 2.0f));
		const std::unique_ptr<AudioSource> source = world.audio->CreateSource(clip, NonSpatial());

		source->Play();

		Samples samples = world.Run(4);
		const float usualStep = BiggestStep(samples);

		// a quarter of a period away from where it is, each time
		source->SetPosition(1.0 + 0.25 / 220.0);
		CHECK(source->GetPosition() == 1.0 + 0.25 / 220.0);
		Append(samples, world.Run(4));

		source->SetPosition(0.5 + 0.75 / 220.0);
		Append(samples, world.Run(4));

		CHECK(BiggestStep(samples) < usualStep * 1.5f);
		CHECK(source->IsPlaying());
		CHECK(source->GetPosition() == doctest::Approx(0.5 + 0.75 / 220.0 + Advanced(3, 1.0f)).epsilon(0.00001));
	}

	TEST_CASE("Voices which are not heard advance")
	{
		AudioSystemOptions options = GetOptions();
		options.SetMaxActiveVoices(1);

		World world;
		world.audio = AudioSystem::Create(options);

		const std::shared_ptr<AudioClip> clip = MakeClip(*world.audio, MakeRamp(sampleRate));

		AudioSourceDescription description = NonSpatial();
		description.priority = 1;
		const std::unique_ptr<AudioSource> heard = world.audio->CreateSource(clip, description);
		description.priority = 0;
		const std::unique_ptr<AudioSource> silent = world.audio->CreateSource(clip, description);

		silent->SetPosition(0.25);
		heard->Play();
		silent->Play();
		world.Run(10);

		CHECK(silent->IsVirtualized());
		CHECK(silent->GetPosition() == doctest::Approx(0.25 + Advanced(10, 1.0f)).epsilon(0.00001));
	}

	TEST_CASE("Frames go to seconds and back exactly")
	{
		// positions are multiples of 1 / 65536 frame, checked up to more than 6 hours at 48 kHz
		constexpr double steps = 65536.0;

		for (const double rate : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
			for (double frame = 1.0; frame < 2147483648.0; frame = std::floor(frame * 1.01) + 1.0)
				for (const double fraction : { 0.0, 1.0 / steps, 0.5, 1.0 - 1.0 / steps })
				{
					const double position = frame + fraction;
					const double back = std::round(position / rate * rate * steps) / steps;

					REQUIRE(back == position);
				}
	}

	TEST_CASE("A paused system sounds nothing and advances nothing")
	{
		World world;
		World reference;

		for (World* pWorld : { &world, &reference })
		{
			pWorld->Add("A", melody, AudioLoadMode::Decode, true, 1.1f).Play();
			pWorld->Add("B", melody, AudioLoadMode::Stream, true).Play();
			pWorld->Add("C", clap, AudioLoadMode::Decode, false);
			pWorld->Run(8);
		}

		CHECK_FALSE(world.audio->IsPaused());
		world.audio->SetPaused(true);
		CHECK(world.audio->IsPaused());

		const double position = world.Get("A").GetPosition();

		CHECK(Peak(world.Run(100)) == 0.0f);
		CHECK(world.Get("A").GetPosition() == position);
		CHECK(world.Get("A").IsPlaying());
		CHECK(world.Get("B").IsPlaying());

		world.audio->SetPaused(false);
		CHECK(world.Run(8) == reference.Run(8));

		// calls work meanwhile and count afterwards
		world.audio->SetPaused(true);
		world.Get("A").Stop();
		world.Get("B").Pause();
		world.Get("C").SetPosition(0.1);
		world.Get("C").Play();
		world.Add("D", melody, AudioLoadMode::Stream, false).Play();
		world.Run(4);

		CHECK(world.Get("A").GetPosition() == 0.0);
		CHECK(world.Get("C").GetPosition() == 0.1);
		CHECK(world.Get("D").GetPosition() == 0.0);
		CHECK_FALSE(world.Get("B").IsPlaying());
		CHECK(world.Get("C").IsPlaying());

		world.audio->SetPaused(false);
		CHECK(Peak(world.Run(4)) > 0.001f);
		CHECK(world.Get("C").GetPosition() == doctest::Approx(0.1 + Advanced(4, 1.0f)));
		CHECK(world.Get("D").GetPosition() == doctest::Approx(Advanced(4, 1.0f)));
	}

	TEST_CASE("A loaded scene goes on exactly where it was")
	{
		for (const unsigned int rate : { 48000u, 44100u })
			for (const AudioLoadMode mode : { AudioLoadMode::Decode, AudioLoadMode::Stream })
				for (const bool isLooping : { false, true })
					for (const float pitch : { 1.0f, 0.73f, 1.31f })
					{
						CAPTURE(rate);
						CAPTURE(mode == AudioLoadMode::Stream);
						CAPTURE(isLooping);
						CAPTURE(pitch);

						World original(rate);
						original.Add("A", melody, mode, isLooping, pitch).Play();
						original.Run(101);

						const std::vector<std::byte> data = original.Save();
						CHECK(Contains(data, "AudioPosition"));

						World loaded(rate);
						loaded.Load(data);
						CHECK((loaded.Save() == data));
						CHECK(loaded.Get("A").GetPosition() == original.Get("A").GetPosition());

						// for a loop past the end of the clip, else up to it
						const Samples expected = original.Run(500);
						const Samples samples = loaded.Run(500);

						// a seek doesn't bring back the state of the resampler of a stream: the phase differs, and where a loop
						// wraps it can be a frame apart from then on
						if (mode == AudioLoadMode::Stream && rate != 48000)
							CHECK(DifferenceWithinAFrame(expected, samples) < 0.04f);
						else
							CHECK(MaxDifference(expected, samples) == 0.0f);

						CHECK(loaded.Get("A").IsPlaying() == isLooping);
						CHECK(loaded.Get("A").IsPlaying() == original.Get("A").IsPlaying());
					}
	}

	TEST_CASE("Paused and ended sources are loaded as they were")
	{
		for (const AudioLoadMode mode : { AudioLoadMode::Decode, AudioLoadMode::Stream })
		{
			CAPTURE(mode == AudioLoadMode::Stream);

			World original;
			original.Add("Paused", melody, mode, false, 1.2f).Play();
			original.Add("Ended", clap, mode, false).Play();

			// quiet enough for the limiter, which would remember the louder sound of the original
			original.Get("Paused").SetVolume(0.3f);
			original.Get("Ended").SetVolume(0.3f);
			original.Run(60);
			original.Get("Paused").Pause();
			original.Run(4);

			const std::vector<std::byte> data = original.Save();

			World loaded;
			loaded.Load(data);
			CHECK((loaded.Save() == data));
			CHECK_FALSE(loaded.Get("Paused").IsPlaying());
			CHECK_FALSE(loaded.Get("Ended").IsPlaying());
			CHECK(Peak(loaded.Run(4)) == 0.0f);
			CHECK((loaded.Save() == data));

			original.Run(4);
			original.Get("Paused").Play();
			loaded.Get("Paused").Play();
			CHECK(MaxDifference(original.Run(50), loaded.Run(50)) == 0.0f);

			// an ended one starts from the beginning again
			original.Get("Paused").Stop();
			loaded.Get("Paused").Stop();
			original.Run(4);
			loaded.Run(4);
			original.Get("Ended").Play();
			loaded.Get("Ended").Play();

			const Samples expected = original.Run(20);
			CHECK(Peak(expected) > 0.01f);
			CHECK(MaxDifference(expected, loaded.Run(20)) == 0.0f);
		}
	}

	TEST_CASE("A scene whose sources are at the start has no positions")
	{
		World world;
		world.Add("A", melody, AudioLoadMode::Decode, true).Play();
		world.Add("B", clap, AudioLoadMode::Decode, false);

		CHECK_FALSE(Contains(world.Save(), "AudioPosition"));

		world.Run(4);
		CHECK(Contains(world.Save(), "AudioPosition"));

		world.Get("A").Stop();
		CHECK_FALSE(Contains(world.Save(), "AudioPosition"));
	}

	TEST_CASE("Loading and saving gives the same bytes while a device plays")
	{
		World original;
		original.Add("A", melody, AudioLoadMode::Decode, true).SetPosition(1.5);
		original.Add("B", melody, AudioLoadMode::Stream, false, 1.3f).SetPosition(2.25);
		original.Get("A").Play();
		original.Get("B").Play();

		const std::vector<std::byte> data = original.Save();

		// without a sound device the system has a silent one, which advances the same way
		AudioSystemOptions options = GetOptions();
		options.SetOffline(false);

		World loaded;
		loaded.audio = AudioSystem::Create(options);
		loaded.audio->GetMasterBus().SetMuted(true);

		const auto wait = [&]()
			{
				for (int i = 0; i < 20; i++)
				{
					loaded.scene.UpdateHeadless();
					loaded.scene.UpdateAudio(*loaded.audio, 0.01f);
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
			};

		loaded.audio->SetPaused(true);
		loaded.Load(data);
		wait();
		CHECK((loaded.Save() == data));

		// the positions do move with the device, so the check above means something
		loaded.audio->SetPaused(false);
		wait();
		CHECK(loaded.Get("A").GetPosition() > 1.5);
		CHECK(loaded.Get("B").GetPosition() > 2.25);

		loaded.audio->SetPaused(true);
		const double position = loaded.Get("A").GetPosition();
		wait();
		CHECK(loaded.Get("A").GetPosition() == position);
	}

	TEST_CASE("A scene without simulation keeps its positions")
	{
		struct Application : TestApplication
		{
			using HeadlessApplication::SetSimulating;
		};

		Application application;

		const Entity entity = application.CreateEntityAt("A", { 0.0f, 0.0f, 2.0f });
		application.scene.AddAudioSource(entity, *application.audio, application.audio->LoadClip(clap), NonSpatial()).source->Play();

		application.SetSimulating(false);
		CHECK(application.audio->IsPaused());

		const std::vector<std::byte> data = SceneFile::Save(application.scene).data;

		CHECK(Peak(application.StepAndRender(1.0f)) == 0.0f);
		CHECK((SceneFile::Save(application.scene).data == data));

		application.SetSimulating(true);
		CHECK_FALSE(application.audio->IsPaused());
		CHECK(Peak(application.StepAndRender(0.1f)) > 0.01f);

		// a pause of the game stays
		application.audio->SetPaused(true);
		application.SetSimulating(false);
		application.SetSimulating(true);
		CHECK(application.audio->IsPaused());
	}

	TEST_CASE("Fragments keep positions and prefabs do not")
	{
		World world;
		world.Add("A", melody, AudioLoadMode::Decode, true);

		// playing, which prefabs keep, but at the start
		world.Get("A").Play();

		const Entity entity = world.scene.FindEntity("A");
		const std::vector<std::byte> fresh = Prefab::CreateFromEntity(world.scene, entity).prefab->GetData();

		world.Get("A").SetPosition(1.25);

		const PrefabCreateResult created = Prefab::CreateFromEntity(world.scene, entity);
		CHECK((created.prefab->GetData() == fresh));

		const PrefabInstance instance = created.prefab->Instantiate(world.scene, world.Context());
		const AudioSource& ofPrefab = *world.scene.GetRegistry().Get<AudioSourceComponent>(instance.root).source;
		CHECK(ofPrefab.GetPosition() == 0.0);
		CHECK(ofPrefab.IsPlaying());

		const std::array entities{ entity };
		const SceneFragment fragment = SceneFragment::Capture(world.scene, entities);

		const SceneLoadResult copy = fragment.Duplicate(world.scene, world.Context());
		CHECK(copy.issues.empty());
		CHECK(world.scene.GetRegistry().Get<AudioSourceComponent>(copy.roots.front()).source->GetPosition() == 1.25);

		world.scene.DestroyEntity(entity);
		world.Run(1);

		const SceneLoadResult restored = fragment.Restore(world.scene, world.Context());
		CHECK(restored.issues.empty());
		CHECK(world.scene.GetRegistry().Get<AudioSourceComponent>(restored.roots.front()).source->GetPosition() == 1.25);
	}

	TEST_CASE("Damaged positions are reported or clamped")
	{
		constexpr double position = 1.23456789;

		World original;
		original.Add("A", melody, AudioLoadMode::Decode, false).SetPosition(position);

		const std::vector<std::byte> data = original.Save();

		for (const double value : { -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 5.0, 1e300 })
		{
			CAPTURE(value);

			World loaded;
			const SceneLoadResult result = SceneFile::Load(loaded.scene, Patch(data, position, value), loaded.Context());

			CHECK_FALSE(result.issues.empty());

			const double loadedPosition = loaded.Get("A").GetPosition();
			CHECK((loadedPosition == 0.0 || loadedPosition == 4.0));
		}

		// without its clip there is no source which could take the position. Neither the id nor the path is known then
		const std::uint64_t id = AssetLibrary::GetShared().Require(melody, AssetType::Audio).GetValue();
		std::vector<std::byte> unknown = data;

		const auto replace = [&](std::span<const std::byte> from, std::span<const std::byte> to)
			{
				const auto found = std::search(unknown.begin(), unknown.end(), from.begin(), from.end());
				REQUIRE(found != unknown.end());

				std::ranges::copy(to, found);
			};

		const std::uint64_t otherId = id ^ 1;
		replace(std::as_bytes(std::span(&id, 1)), std::as_bytes(std::span(&otherId, 1)));

		constexpr std::string_view name = "Melody.wav";
		constexpr std::string_view otherName = "Melodx.wav";
		replace(std::as_bytes(std::span(name)), std::as_bytes(std::span(otherName)));

		World loaded;
		const SceneLoadResult result = SceneFile::Load(loaded.scene, unknown, loaded.Context());

		CHECK(std::ranges::any_of(result.issues, [](const std::string& issue) { return issue.find("AudioPosition") != std::string::npos; }));
	}

	TEST_CASE("Editing a source keeps its position unless the clip changes")
	{
		World world;
		world.Add("A", melody, AudioLoadMode::Decode, false).SetPosition(1.5);

		const Entity entity = world.scene.FindEntity("A");
		std::string name;

		for (const ComponentAccess::Component& component : ComponentAccess::GetComponents(world.scene, entity))
		{
			CHECK(component.name != "AudioPosition");

			if (component.name.starts_with("AudioSource"))
				name = component.name;
		}

		REQUIRE_FALSE(name.empty());

		const auto set = [&](std::string_view path, DynamicValue value)
			{
				CHECK(ComponentAccess::Set(world.scene, entity, name, path, std::move(value), world.Context()).empty());
			};

		// both make a new source
		set("description.radius", DynamicValue::Make(2.0f));
		CHECK(world.Get("A").GetPosition() == 1.5);
		set("isStreamed", DynamicValue::Make(true));
		CHECK(world.Get("A").GetPosition() == 1.5);

		set("clip", DynamicValue::Make(clap));
		CHECK(world.Get("A").GetPosition() == 0.0);
	}
}
