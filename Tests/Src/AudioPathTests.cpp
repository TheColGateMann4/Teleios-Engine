// sound pathfinding around walls and through doorways
#include "AudioTestTools.h"

#include "Audio/AudioPathfinder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

namespace
{
	// concrete wall at z = 0 blocking the center, with a 3 m opening on the given side (-1 left, +1 right)
	std::vector<AudioMeshDescription> MakeSingleDoorway(float side)
	{
		return
		{
			AudioTestTools::MakeBox({ 12.5f, 10.0f, 0.25f }, { side * 17.5f, 0.0f, 0.0f }, AudioMaterial::Concrete()),
			AudioTestTools::MakeBox({ 16.0f, 10.0f, 0.25f }, { -side * 14.0f, 0.0f, 0.0f }, AudioMaterial::Concrete())
		};
	}

	void AddMeshes(AudioPathfinder& pathfinder, const std::vector<AudioMeshDescription>& meshes)
	{
		for (const AudioMeshDescription& mesh : meshes)
			pathfinder.AddMesh(mesh);
	}

	std::vector<std::unique_ptr<AudioGeometry>> AddGeometry(AudioSystem& audio, const std::vector<AudioMeshDescription>& meshes)
	{
		std::vector<std::unique_ptr<AudioGeometry>> geometry;
		geometry.reserve(meshes.size());

		for (const AudioMeshDescription& mesh : meshes)
			geometry.push_back(audio.CreateGeometry(mesh));

		return geometry;
	}

	AudioTestTools::Samples RenderBehindWall(const std::vector<AudioMeshDescription>& meshes,
		const AudioSystemOptions& options = AudioTestTools::GetOptions(), AudioSourceDescription description = {})
	{
		const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
		audio->SetListener(AudioTestTools::MakePose(0.0f, 0.0f, -2.0f));
		const std::vector<std::unique_ptr<AudioGeometry>> geometry = AddGeometry(*audio, meshes);

		description.isLooping = true;
		description.hasReflections = false;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(
			AudioTestTools::MakeClip(*audio, AudioTestTools::MakeNoise(0.5f, 1.0f)),
			description, AudioTestTools::MakePose(0.0f, 0.0f, 2.0f));
		source->Play();

		return AudioTestTools::Render(*audio, 0.5f);
	}
}

TEST_SUITE("AudioPaths")
{
	TEST_CASE("Pathfinder returns a direct zero-bend path when line of sight is free")
	{
		AudioPathfinder pathfinder;
		const DirectX::XMFLOAT3 listener = { 0.0f, 0.0f, -2.0f };
		const DirectX::XMFLOAT3 source = { 0.0f, 0.0f, 4.0f };

		pathfinder.Update(listener);

		CHECK(pathfinder.IsVisible(listener, source));

		const AudioPathResult result = pathfinder.Find(listener, source);

		REQUIRE(result.count == 1);
		CHECK(result.ways[0].bend == doctest::Approx(0.0f));
		CHECK(result.ways[0].length == doctest::Approx(6.0f).epsilon(0.001));
		CHECK(result.ways[0].direction.z == doctest::Approx(1.0f).epsilon(0.001));
	}

	TEST_CASE("Pathfinder routes around a wall through a left or right opening")
	{
		const DirectX::XMFLOAT3 listener = { 0.0f, 0.0f, -2.0f };
		const DirectX::XMFLOAT3 source = { 0.0f, 0.0f, 2.0f };

		for (const float side : { -1.0f, 1.0f })
		{
			CAPTURE(side);

			AudioPathfinder pathfinder;
			AddMeshes(pathfinder, MakeSingleDoorway(side));
			pathfinder.Update(listener);

			CHECK_FALSE(pathfinder.IsVisible(listener, source));

			const AudioPathResult result = pathfinder.Find(listener, source);

			REQUIRE(result.count >= 1);

			if (side < 0.0f)
				CHECK(result.ways[0].direction.x < 0.0f);
			else
				CHECK(result.ways[0].direction.x > 0.0f);

			CHECK(result.ways[0].length > 4.0f);
			CHECK(result.ways[0].bend > 0.0f);
		}
	}

	TEST_CASE("Pathfinder finds no path out of a sealed enclosure")
	{
		AudioPathfinder pathfinder;
		const DirectX::XMFLOAT3 listener = { 0.0f, 0.0f, -2.0f };
		const DirectX::XMFLOAT3 source = { 0.0f, 0.0f, 2.0f };

		const AudioMaterial concrete = AudioMaterial::Concrete();
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 2.5f, 2.5f, 0.25f }, { 0.0f, 0.0f, 0.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 2.5f, 2.5f, 0.25f }, { 0.0f, 0.0f, 4.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 0.25f, 2.5f, 2.5f }, { -2.0f, 0.0f, 2.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 0.25f, 2.5f, 2.5f }, { 2.0f, 0.0f, 2.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 2.5f, 0.25f, 2.5f }, { 0.0f, -2.0f, 2.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 2.5f, 0.25f, 2.5f }, { 0.0f, 2.0f, 2.0f }, concrete));

		pathfinder.Update(listener);

		CHECK_FALSE(pathfinder.IsVisible(listener, source));
		CHECK(pathfinder.Find(listener, source).count == 0);
	}

	TEST_CASE("Movable door seals and restores the path")
	{
		const DirectX::XMFLOAT3 listener = { 0.0f, 0.0f, -2.0f };
		const DirectX::XMFLOAT3 source = { 0.0f, 0.0f, 2.0f };

		AudioPathfinder pathfinder;
		AddMeshes(pathfinder, MakeSingleDoorway(-1.0f));

		const AudioPose openPose = AudioTestTools::MakePose(-3.5f, 0.0f, 50.0f);
		const AudioPose closedPose = AudioTestTools::MakePose(-3.5f, 0.0f, 0.0f);
		const AudioPathfinder::MeshId doorId = pathfinder.AddMesh(
			AudioTestTools::MakeBox({ 1.6f, 10.0f, 0.25f }, openPose.position, AudioMaterial::Concrete(), true));

		pathfinder.Update(listener);
		REQUIRE(pathfinder.Find(listener, source).count >= 1);

		pathfinder.SetMeshPose(doorId, closedPose);
		CHECK(pathfinder.Find(listener, source).count == 0);

		SUBCASE("moving door open restores path immediately")
		{
			pathfinder.SetMeshPose(doorId, openPose);
			CHECK(pathfinder.Find(listener, source).count >= 1);
		}

		SUBCASE("removing door restores path immediately")
		{
			pathfinder.RemoveMesh(doorId);
			CHECK(pathfinder.Find(listener, source).count >= 1);
		}

		SUBCASE("removing door after a search while closed restores path on update")
		{
			for (int i = 0; i < 30; i++)
				pathfinder.Update(listener);

			CHECK(pathfinder.Find(listener, source).count == 0);

			pathfinder.RemoveMesh(doorId);

			for (int i = 0; i < 30; i++)
				pathfinder.Update(listener);

			CHECK(pathfinder.Find(listener, source).count >= 1);
		}
	}

	TEST_CASE("Pathfinder finds two symmetric ways through separated openings")
	{
		const DirectX::XMFLOAT3 listener = { 0.0f, 0.0f, -2.0f };
		const DirectX::XMFLOAT3 source = { 0.0f, 0.0f, 2.0f };

		AudioPathfinder pathfinder;
		const AudioMaterial concrete = AudioMaterial::Concrete();
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 11.5f, 10.0f, 0.25f }, { -18.5f, 0.0f, 0.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 3.0f, 10.0f, 0.25f }, { 0.0f, 0.0f, 0.0f }, concrete));
		pathfinder.AddMesh(AudioTestTools::MakeBox({ 11.5f, 10.0f, 0.25f }, { 18.5f, 0.0f, 0.0f }, concrete));

		pathfinder.Update(listener);

		const AudioPathResult result = pathfinder.Find(listener, source);

		REQUIRE(result.count == 2);
		CHECK(result.ways[0].direction.x * result.ways[1].direction.x < 0.0f);
		// 1.5 m grid quantization causes small asymmetry between the two tightened paths
		CHECK(result.ways[0].length == doctest::Approx(result.ways[1].length).epsilon(0.15));
		CHECK(result.ways[0].bend == doctest::Approx(result.ways[1].bend).epsilon(0.35));
	}

	TEST_CASE("AudioPathLoss attenuates more for sharper bends and higher bands")
	{
		for (int band = 0; band < 3; band++)
		{
			CAPTURE(band);
			CHECK(AudioPathLoss::GetGain(0.0f, band) == doctest::Approx(1.0f));
			CHECK(AudioPathLoss::GetGain(0.5f, band) > AudioPathLoss::GetGain(1.5f, band));
			CHECK(AudioPathLoss::GetGain(1.5f, band) > AudioPathLoss::GetGain(3.0f, band));
			CHECK(AudioPathLoss::GetGain(AudioPathLoss::maxBend, band) == doctest::Approx(AudioPathLoss::GetGain(AudioPathLoss::maxBend + 1.0f, band)));
		}

		CHECK(AudioPathLoss::GetGain(1.0f, 0) > AudioPathLoss::GetGain(1.0f, 1));
		CHECK(AudioPathLoss::GetGain(1.0f, 1) > AudioPathLoss::GetGain(1.0f, 2));
	}

	TEST_CASE("Doorway sound pans toward the opening and is louder than behind a closed wall")
	{
		const AudioTestTools::Samples leftDoor = RenderBehindWall(MakeSingleDoorway(-1.0f));
		const AudioTestTools::Samples rightDoor = RenderBehindWall(MakeSingleDoorway(1.0f));
		const AudioTestTools::Samples closed = RenderBehindWall({
			AudioTestTools::MakeBox({ 30.0f, 10.0f, 0.25f }, { 0.0f, 0.0f, 0.0f }, AudioMaterial::Concrete()) });

		CHECK(AudioTestTools::Rms(leftDoor, AudioTestTools::left, 0.1f) > AudioTestTools::Rms(leftDoor, AudioTestTools::right, 0.1f) * 1.25f);
		CHECK(AudioTestTools::Rms(rightDoor, AudioTestTools::right, 0.1f) > AudioTestTools::Rms(rightDoor, AudioTestTools::left, 0.1f) * 1.25f);
		CHECK(AudioTestTools::Rms(leftDoor, 0.1f) > AudioTestTools::Rms(closed, 0.1f) * 3.0f);
		CHECK(AudioTestTools::Rms(rightDoor, 0.1f) > AudioTestTools::Rms(closed, 0.1f) * 3.0f);
	}

	TEST_CASE("GetPathLevel is positive behind a doorway wall and zero in line of sight")
	{
		const std::unique_ptr<AudioSystem> audio = AudioTestTools::CreateSystem();
		audio->SetListener(AudioTestTools::MakePose(0.0f, 0.0f, -2.0f));
		const std::vector<std::unique_ptr<AudioGeometry>> geometry = AddGeometry(*audio, MakeSingleDoorway(-1.0f));

		AudioSourceDescription description;
		description.isLooping = true;
		description.hasReflections = false;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(
			AudioTestTools::MakeClip(*audio, AudioTestTools::MakeNoise(0.5f, 1.0f)),
			description, AudioTestTools::MakePose(0.0f, 0.0f, 2.0f));
		source->Play();

		AudioTestTools::Render(*audio, 0.2f);
		CHECK(source->GetOcclusion() < 0.1f);
		CHECK(source->GetPathLevel() > 0.0f);

		source->Teleport(AudioTestTools::MakePose(0.0f, 0.0f, -1.0f));
		AudioTestTools::Render(*audio, 0.2f);
		CHECK(source->GetOcclusion() == doctest::Approx(1.0f));
		CHECK(source->GetPathLevel() == 0.0f);
	}

	TEST_CASE("Disabling paths removes doorway sound and sets path level to zero")
	{
		const std::vector<AudioMeshDescription> doorway = MakeSingleDoorway(-1.0f);
		const float enabledLevel = AudioTestTools::Rms(RenderBehindWall(doorway), 0.1f);

		const auto checkDisabled = [&](const AudioSystemOptions& options, AudioSourceDescription description)
			{
				const std::unique_ptr<AudioSystem> audio = AudioSystem::Create(options);
				audio->SetListener(AudioTestTools::MakePose(0.0f, 0.0f, -2.0f));
				const std::vector<std::unique_ptr<AudioGeometry>> geometry = AddGeometry(*audio, doorway);

				description.isLooping = true;
				description.hasReflections = false;

				const std::unique_ptr<AudioSource> source = audio->CreateSource(
					AudioTestTools::MakeClip(*audio, AudioTestTools::MakeNoise(0.5f, 1.0f)),
					description, AudioTestTools::MakePose(0.0f, 0.0f, 2.0f));
				source->Play();

				const AudioTestTools::Samples samples = AudioTestTools::Render(*audio, 0.5f);

				CHECK(source->GetPathLevel() == 0.0f);
				CHECK(AudioTestTools::Rms(samples, 0.1f) < enabledLevel * 0.3f);
			};

		SUBCASE("disabled on the source")
		{
			AudioSourceDescription description;
			description.hasPaths = false;

			checkDisabled(AudioTestTools::GetOptions(), description);
		}

		SUBCASE("disabled on the system")
		{
			AudioSystemOptions options = AudioTestTools::GetOptions();
			options.SetPathsEnabled(false);

			checkDisabled(options, {});
		}
	}

	TEST_CASE("Moving across the doorway edge transitions path level smoothly without clicks")
	{
		const std::unique_ptr<AudioSystem> audio = AudioTestTools::CreateSystem();
		audio->SetListener(AudioTestTools::MakePose(0.0f, 0.0f, -2.0f));
		const std::vector<std::unique_ptr<AudioGeometry>> geometry = AddGeometry(*audio, MakeSingleDoorway(-1.0f));

		AudioSourceDescription description;
		description.isLooping = true;
		description.hasReflections = false;

		const std::unique_ptr<AudioSource> source = audio->CreateSource(
			AudioTestTools::MakeClip(*audio, AudioTestTools::MakeTone(200.0f, 0.5f, 1.0f)),
			description, AudioTestTools::MakePose(-6.0f, 0.0f, 2.0f));
		source->Play();

		// settle the startup ramp in unobstructed line of sight before crossing the edge
		AudioTestTools::Render(*audio, 0.15f);
		REQUIRE(source->GetPathLevel() == 0.0f);

		float previousPathLevel = source->GetPathLevel();
		float maxPathLevelStep = 0.0f;

		const AudioTestTools::Samples samples = AudioTestTools::Render(*audio, 1.2f, [&](float time)
			{
				const float currentPathLevel = source->GetPathLevel();
				maxPathLevelStep = std::max(maxPathLevelStep, std::fabs(currentPathLevel - previousPathLevel));
				previousPathLevel = currentPathLevel;

				const float x = -6.0f + 8.0f * std::min(time, 1.0f);
				source->SetPose(AudioTestTools::MakePose(x, 0.0f, 2.0f));
			});

		const float finalPathLevel = source->GetPathLevel();

		CAPTURE(AudioTestTools::BiggestStep(samples));
		CAPTURE(maxPathLevelStep);
		CAPTURE(finalPathLevel);
		CHECK(AudioTestTools::BiggestStep(samples) < 0.05f);
		CHECK(finalPathLevel > 0.01f);
		// GetPathLevel() jumps from 0 to the initial path value when occlusion first drops; audio output itself is gated by (1 - occlusion)
		CHECK(maxPathLevelStep < finalPathLevel * 0.75f);
	}

	TEST_CASE("Reflections through an open doorway are louder than behind a sealed wall")
	{
		const auto tailForPartition = [](const std::vector<AudioMeshDescription>& partition)
			{
				const std::unique_ptr<AudioSystem> audio = AudioTestTools::CreateSystem();
				audio->SetListener(AudioTestTools::MakePose(0.0f, 0.0f, -1.5f));

				const std::vector<std::unique_ptr<AudioGeometry>> room = AudioTestTools::MakeRoom(*audio, AudioMaterial::Concrete());
				const std::vector<std::unique_ptr<AudioGeometry>> wall = AddGeometry(*audio, partition);

				const std::unique_ptr<AudioSource> source = audio->CreateSource(
					AudioTestTools::MakeClip(*audio, AudioTestTools::MakeBurst(0.8f, 0.08f, 0.02f)),
					{}, AudioTestTools::MakePose(1.5f, 0.0f, 3.5f));
				source->Play();

				const AudioTestTools::Samples samples = AudioTestTools::Render(*audio, 1.0f);

				return AudioTestTools::Rms(samples, 0.15f, 0.9f);
			};

		const float sealedTail = tailForPartition({
			AudioTestTools::MakeBox({ 4.25f, 2.25f, 0.25f }, { 0.0f, 0.0f, 1.0f }, AudioMaterial::Concrete()) });
		const float openDoorTail = tailForPartition({
			AudioTestTools::MakeBox({ 0.375f, 2.25f, 0.25f }, { -3.875f, 0.0f, 1.0f }, AudioMaterial::Concrete()),
			AudioTestTools::MakeBox({ 2.375f, 2.25f, 0.25f }, { 1.875f, 0.0f, 1.0f }, AudioMaterial::Concrete()) });

		CAPTURE(sealedTail);
		CAPTURE(openDoorTail);
		CHECK(openDoorTail > 0.0001f);
		CHECK(openDoorTail > sealedTail * 5.0f);
	}
}
