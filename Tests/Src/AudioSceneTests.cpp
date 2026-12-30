// sources and geometry of entities
#include "TestApplication.h"

#include "Scene/PrimitiveMesh.h"
#include "Scene/Components/AudioGeometryComponent.h"
#include "Scene/Components/AudioReverbVolumeComponent.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/CameraComponent.h"

#include <doctest/doctest.h>

using namespace AudioTestTools;

namespace
{
	constexpr float halfPi = 1.57079633f;

	// entity with a looping, playing noise source
	Entity AddSound(TestApplication& application, DirectX::XMFLOAT3 position)
	{
		const Entity entity = application.CreateEntityAt("Sound", position);

		AudioSourceDescription description;
		description.isLooping = true;
		description.hasReflections = false;

		application.scene.AddAudioSource(entity, *application.audio, MakeClip(*application.audio, MakeNoise(0.5f, 1.0f)), description).source->Play();

		return entity;
	}

	AudioSource& GetSource(TestApplication& application, Entity entity)
	{
		return *application.scene.GetRegistry().Get<AudioSourceComponent>(entity).source;
	}

	float Occlusion(TestApplication& application, Entity sound)
	{
		application.StepAndRender(0.05f);

		return GetSource(application, sound).GetOcclusion();
	}

	AudioMeshDescription BoxMesh(DirectX::XMFLOAT3 halfExtents, bool isMovable = false)
	{
		PrimitiveDescription description;
		description.type = PrimitiveType::Box;
		description.halfExtents = halfExtents;

		AudioMeshDescription mesh = PrimitiveMesh::GetAudioMesh(description, AudioMaterial::Concrete());
		mesh.isMovable = isMovable;

		return mesh;
	}
}

TEST_SUITE("AudioScene")
{
	TEST_CASE("The listener follows the active camera")
	{
		TestApplication application;

		const Entity camera = application.CreateEntityAt("Camera", { 0.0f, 0.0f, 0.0f });
		application.scene.GetRegistry().Add<CameraComponent>(camera);
		application.scene.SetActiveCamera(camera);

		AddSound(application, { 3.0f, 0.0f, 0.0f });

		const Samples onTheRight = application.StepAndRender(0.3f);
		CHECK(Rms(onTheRight, right, 0.1f) > Rms(onTheRight, left, 0.1f) * 1.5f);

		application.GetTransform(camera).SetPosition({ 6.0f, 0.0f, 0.0f });

		const Samples onTheLeft = application.StepAndRender(0.3f);
		CHECK(Rms(onTheLeft, left, 0.1f) > Rms(onTheLeft, right, 0.1f) * 1.5f);

		// looking back swaps the sides
		application.GetTransform(camera).SetEulerRotation({ 0.0f, 2.0f * halfPi, 0.0f });

		const Samples turned = application.StepAndRender(0.3f);
		CHECK(Rms(turned, right, 0.1f) > Rms(turned, left, 0.1f) * 1.5f);
	}

	TEST_CASE("Camera switches and jumps do not change the pitch")
	{
		TestApplication application;

		const auto createCamera = [&](float z)
			{
				const Entity camera = application.CreateEntityAt("Camera", { 0.0f, 0.0f, z });
				application.scene.GetRegistry().Add<CameraComponent>(camera);

				return camera;
			};

		const Entity first = createCamera(0.0f);
		const Entity second = createCamera(20.0f);
		application.scene.SetActiveCamera(first);

		const Entity sound = application.CreateEntityAt("Sound", { 0.0f, 0.0f, 40.0f });

		AudioSourceDescription description = PlainSpatial();
		description.isLooping = true;
		application.scene.AddAudioSource(sound, *application.audio, MakeClip(*application.audio, MakeTone(1000.0f, 0.8f, 1.0f)), description).source->Play();

		const auto pitch = [&]()
			{
				const Samples samples = application.StepAndRender(0.1f);

				return PeakFrequency(samples, left, 400.0f, 2200.0f, 0.0f, 0.05f);
			};

		application.StepAndRender(0.3f);

		application.scene.SetActiveCamera(second);
		CHECK(pitch() == doctest::Approx(1000.0f).epsilon(0.01));

		// the first camera takes over from a destroyed one
		application.StepAndRender(0.2f);
		application.scene.DestroyEntity(second);
		CHECK(pitch() == doctest::Approx(1000.0f).epsilon(0.01));
		CHECK(application.scene.GetActiveCamera() == first);

		application.StepAndRender(0.2f);
		application.GetTransform(first).SetPosition({ 0.0f, 0.0f, 20.0f });
		application.scene.TeleportListener();
		CHECK(pitch() == doctest::Approx(1000.0f).epsilon(0.01));

		// without the call a jump is taken for movement
		application.StepAndRender(0.2f);
		application.GetTransform(first).SetPosition({ 0.0f, 0.0f, 0.0f });
		CHECK(pitch() < 950.0f);
	}

	TEST_CASE("A source on a child follows its parent")
	{
		TestApplication application;

		const Entity parent = application.CreateEntityAt("Parent", { 2.0f, 0.0f, 0.0f });
		const Entity child = application.CreateEntityAt("Child", { 1.0f, 0.0f, 0.0f });
		application.scene.SetParent(child, parent);

		AudioSourceDescription description;
		description.isLooping = true;
		application.scene.AddAudioSource(child, *application.audio, MakeClip(*application.audio, MakeNoise(0.5f, 1.0f)), description).source->Play();

		// right from the start
		CHECK(GetSource(application, child).GetPose().position.x == doctest::Approx(3.0f));

		const Samples onTheRight = application.StepAndRender(0.3f);
		CHECK(Rms(onTheRight, right, 0.1f) > Rms(onTheRight, left, 0.1f) * 1.5f);

		application.GetTransform(parent).SetPosition({ -4.0f, 0.0f, 0.0f });

		const Samples onTheLeft = application.StepAndRender(0.3f);
		CHECK(GetSource(application, child).GetPose().position.x == doctest::Approx(-3.0f));
		CHECK(Rms(onTheLeft, left, 0.1f) > Rms(onTheLeft, right, 0.1f) * 1.5f);
	}

	TEST_CASE("A destroyed entity stops its source")
	{
		TestApplication application;

		const Entity sound = AddSound(application, { 0.0f, 0.0f, 2.0f });

		CHECK(Rms(application.StepAndRender(0.1f)) > 0.01f);
		CHECK(application.audio->GetPlayingSourceCount() == 1);

		application.scene.DestroyEntity(sound);

		const Samples samples = application.StepAndRender(0.2f);

		CHECK(application.audio->GetPlayingSourceCount() == 0);
		CHECK(Rms(samples, 0.05f) < 0.000001f);
	}

	TEST_CASE("Geometry is placed at the pose of its entity")
	{
		TestApplication application;

		// listener at the origin, the path to the source runs along +Z
		const Entity sound = AddSound(application, { 0.0f, 0.0f, 6.0f });
		CHECK(Occlusion(application, sound) == doctest::Approx(1.0f));

		SUBCASE("position")
		{
			const Entity wall = application.CreateEntityAt("Wall", { 0.0f, 0.0f, 3.0f });
			application.scene.AddAudioGeometry(wall, *application.audio, BoxMesh({ 3.0f, 3.0f, 0.1f }));

			CHECK(Occlusion(application, sound) < 0.1f);
		}

		SUBCASE("beside the path")
		{
			// thin along X, so it lies next to the path until it is turned
			const Entity wall = application.CreateEntityAt("Wall", { 1.5f, 0.0f, 3.0f });
			application.scene.AddAudioGeometry(wall, *application.audio, BoxMesh({ 0.1f, 3.0f, 3.0f }));

			CHECK(Occlusion(application, sound) == doctest::Approx(1.0f));
		}

		SUBCASE("rotation")
		{
			const Entity wall = application.CreateEntityAt("Wall", { 1.5f, 0.0f, 3.0f });
			application.GetTransform(wall).SetEulerRotation({ 0.0f, halfPi, 0.0f });
			application.scene.AddAudioGeometry(wall, *application.audio, BoxMesh({ 0.1f, 3.0f, 3.0f }));

			CHECK(Occlusion(application, sound) < 0.1f);
		}

		SUBCASE("scale")
		{
			// without the scale the box would be beside the path
			const Entity wall = application.CreateEntityAt("Wall", { 2.0f, 0.0f, 3.0f });
			application.GetTransform(wall).SetScale({ 8.0f, 8.0f, 1.0f });
			application.scene.AddAudioGeometry(wall, *application.audio, BoxMesh({ 0.5f, 0.5f, 0.1f }));

			CHECK(Occlusion(application, sound) < 0.1f);
		}

		SUBCASE("parent")
		{
			const Entity parent = application.CreateEntityAt("Parent", { 10.0f, 0.0f, 3.0f });
			application.GetTransform(parent).SetEulerRotation({ 0.0f, 2.0f * halfPi, 0.0f });

			const Entity wall = application.CreateEntityAt("Wall", { 10.0f, 0.0f, 0.0f });
			application.scene.SetParent(wall, parent);
			application.scene.AddAudioGeometry(wall, *application.audio, BoxMesh({ 3.0f, 3.0f, 0.1f }));

			CHECK(Occlusion(application, sound) < 0.1f);
		}
	}

	TEST_CASE("Movable geometry follows its entity")
	{
		TestApplication application;

		const Entity sound = AddSound(application, { 0.0f, 0.0f, 6.0f });

		const Entity parent = application.CreateEntityAt("Parent", { 0.0f, 0.0f, 3.0f });
		const Entity door = application.scene.CreateEntity("Door");
		application.scene.SetParent(door, parent);
		application.scene.AddAudioGeometry(door, *application.audio, BoxMesh({ 3.0f, 3.0f, 0.1f }, true));

		CHECK(Occlusion(application, sound) < 0.1f);

		application.GetTransform(door).SetPosition({ 20.0f, 0.0f, 0.0f });
		CHECK(Occlusion(application, sound) == doctest::Approx(1.0f));

		application.GetTransform(parent).SetPosition({ -20.0f, 0.0f, 3.0f });
		CHECK(Occlusion(application, sound) < 0.1f);

		application.scene.DestroyEntity(parent);
		CHECK(Occlusion(application, sound) == doctest::Approx(1.0f));
	}

	TEST_CASE("Duplicates and destroyed entities throw")
	{
		TestApplication application;

		const Entity entity = AddSound(application, { 0.0f, 0.0f, 2.0f });
		const std::shared_ptr<AudioClip> clip = MakeClip(*application.audio, MakeNoise(0.5f, 0.1f));

		CHECK_THROWS_AS(application.scene.AddAudioSource(entity, *application.audio, clip), ErrorHandler::Exception);

		application.scene.AddAudioGeometry(entity, *application.audio, BoxMesh({ 0.1f, 0.1f, 0.1f }));
		CHECK_THROWS_AS(application.scene.AddAudioGeometry(entity, *application.audio, BoxMesh({ 0.1f, 0.1f, 0.1f })), ErrorHandler::Exception);

		const Entity destroyed = application.scene.CreateEntity("Destroyed");
		application.scene.DestroyEntity(destroyed);

		CHECK_THROWS_AS(application.scene.AddAudioSource(destroyed, *application.audio, clip), ErrorHandler::Exception);
		CHECK_THROWS_AS(application.scene.AddAudioGeometry(destroyed, *application.audio, BoxMesh({ 0.1f, 0.1f, 0.1f })), ErrorHandler::Exception);
	}

	TEST_CASE("AudioReverbVolumeComponent follows its entity transform")
	{
		TestApplication application;

		const Entity entity = application.CreateEntityAt("ReverbVolume", { 10.0f, 0.0f, 0.0f });
		const AudioReverbVolumeDescription description;
		AudioReverbVolumeComponent& component = application.scene.AddAudioReverbVolume(entity, *application.audio, description);

		CHECK(component.volume->GetPose().position.x == doctest::Approx(10.0f));
		CHECK(component.volume->GetPose().position.y == doctest::Approx(0.0f));
		CHECK(component.volume->GetPose().position.z == doctest::Approx(0.0f));

		application.GetTransform(entity).SetPosition({ 0.0f, 0.0f, 20.0f });
		application.scene.UpdateHeadless();
		application.scene.UpdateAudio(*application.audio, 0.016f);

		CHECK(component.volume->GetPose().position.x == doctest::Approx(0.0f));
		CHECK(component.volume->GetPose().position.y == doctest::Approx(0.0f));
		CHECK(component.volume->GetPose().position.z == doctest::Approx(20.0f));

		CHECK_THROWS_AS(application.scene.AddAudioReverbVolume(entity, *application.audio, description), ErrorHandler::Exception);
	}
}
