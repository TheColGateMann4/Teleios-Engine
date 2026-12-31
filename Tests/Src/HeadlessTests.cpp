// the application without a window and a GPU
#include "TestApplication.h"

#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/CameraComponent.h"

#include "Animation/AnimationSets.h"
#include "Assets/ModelContent.h"

#include "Macros/KeyMacros.h"

#include <doctest/doctest.h>

#include <thread>

namespace
{
	struct DoomedComponent
	{
		unsigned int framesLeft = 0;
	};
}

TEST_SUITE("Headless")
{
	TEST_CASE("Key codes of letters are their characters")
	{
		const int keys[] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
			KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z };

		for (int i = 0; i < 26; i++)
			CHECK(keys[i] == 'A' + i);
	}

	TEST_CASE("Stages run in order")
	{
		TestApplication application;
		std::vector<std::string> events;
		unsigned int initializeCount = 0;

		application.initializeScene = [&]()
			{
				initializeCount++;

				application.scene.AddSystem(UpdateStage::Fixed, "Fixed", [&](Scene&, float) { events.push_back("fixed system"); });
				application.scene.AddSystem(UpdateStage::Normal, "Normal", [&](Scene&, float) { events.push_back("normal system"); });
				application.scene.AddSystem(UpdateStage::Late, "Late", [&](Scene&, float) { events.push_back("late system"); });
			};

		application.fixedUpdate = [&](float) { events.push_back("fixed hook"); };
		application.update = [&](float) { events.push_back("update"); };
		application.lateUpdate = [&](float) { events.push_back("late update"); };

		application.Initialize();
		application.Initialize();
		CHECK(initializeCount == 1);
		CHECK(events.empty());

		// two steps of 0.02 s fit
		application.Step(0.05f);

		const std::vector<std::string> expected = { "fixed system", "fixed hook", "fixed system", "fixed hook",
			"normal system", "update", "late system", "late update" };

		CHECK(events == expected);

		events.clear();
		application.Step(0.0f);

		CHECK(events == std::vector<std::string>{ "normal system", "update", "late system", "late update" });
		CHECK(initializeCount == 1);
	}

	TEST_CASE("A model and its animations are loaded from the imported files")
	{
		const std::string path = "Assets/Models/glTF/Fox/glTF/Fox.gltf";

		const ModelData model = ModelContent::Load(path);
		CHECK_FALSE(model.meshes.empty());
		CHECK_FALSE(model.nodes.empty());

		const std::shared_ptr<const AnimationSet> set = AnimationSets::Load(path, 0.01f);
		CHECK(set->skeleton.GetJointCount() == model.nodes.size());
		CHECK(set->clips.size() == 3);

		TestApplication application;
		const Entity entity = application.scene.CreateEntity("fox");
		application.scene.GetRegistry().Add<AnimatorComponent>(entity, set).Play("Walk");

		application.Step(0.1f);
		CHECK(application.scene.GetRegistry().Get<AnimatorComponent>(entity).GetTime() == doctest::Approx(0.1f));
	}

	TEST_CASE("Step initializes first")
	{
		TestApplication application;
		unsigned int initializeCount = 0;

		application.initializeScene = [&]() { initializeCount++; };
		application.Step(0.01f);

		CHECK(initializeCount == 1);
	}

	TEST_CASE("Many entities are created and destroyed over several frames")
	{
		TestApplication application;

		application.CreateEntityAt("Stays", {});
		application.Step(0.01f);

		const size_t startCount = application.scene.GetRegistry().GetEntityCount();
		std::vector<Entity> entities;

		for (unsigned int frame = 0; frame < 5; frame++)
		{
			for (unsigned int i = 0; i < 2000; i++)
				entities.push_back(application.scene.CreateEntity("Many"));

			application.Step(0.01f);
		}

		CHECK(application.scene.GetRegistry().GetEntityCount() == startCount + 10000);

		for (unsigned int frame = 0; frame < 5; frame++)
		{
			for (unsigned int i = 0; i < 2000; i++)
				application.scene.DestroyEntity(entities[frame * 2000 + i]);

			application.Step(0.01f);
		}

		CHECK(application.scene.GetRegistry().GetEntityCount() == startCount);
		CHECK(application.scene.GetRootEntities().size() == startCount);
	}

	TEST_CASE("Systems can destroy entities")
	{
		TestApplication application;

		application.scene.AddSystem(UpdateStage::Normal, "Doom", [](Scene& scene, float)
			{
				scene.GetRegistry().ForEach<DoomedComponent>([&](Entity entity, DoomedComponent& doomed)
					{
						if (doomed.framesLeft == 0)
							scene.DestroyEntity(entity);
						else
							doomed.framesLeft--;
					});
			});

		for (unsigned int i = 0; i < 100; i++)
		{
			const Entity parent = application.scene.CreateEntity("Doomed");
			application.scene.GetRegistry().Add<DoomedComponent>(parent).framesLeft = i % 5;
			application.scene.SetParent(application.scene.CreateEntity("Child of doomed"), parent);
		}

		for (unsigned int frame = 0; frame < 6; frame++)
			application.Step(0.01f);

		CHECK(application.scene.GetRegistry().GetEntityCount() == 0);
	}

	TEST_CASE("The active camera falls back to the oldest other one")
	{
		TestApplication application;
		Scene& scene = application.scene;

		const auto createCamera = [&]()
			{
				const Entity camera = scene.CreateEntity("Camera");
				scene.GetRegistry().Add<CameraComponent>(camera);

				return camera;
			};

		const Entity first = createCamera();
		const Entity second = createCamera();
		const Entity third = createCamera();

		scene.SetActiveCamera(second);
		application.Step(0.01f);

		scene.DestroyEntity(second);
		application.Step(0.01f);
		CHECK(scene.GetActiveCamera() == first);

		scene.DestroyEntity(first);
		application.Step(0.01f);
		CHECK(scene.GetActiveCamera() == third);

		scene.DestroyEntity(third);
		application.Step(0.01f);
		CHECK(scene.GetActiveCamera().IsNull());
	}

	TEST_CASE("Run ends when exit is requested from another thread")
	{
		TestApplication application;
		unsigned int frameCount = 0;

		// guard, so a broken exit fails instead of hanging
		constexpr unsigned int maxFrameCount = 1000;

		application.update = [&](float)
			{
				if (++frameCount == maxFrameCount)
					application.RequestExit();
			};

		std::thread thread([&]()
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(200));
				application.RequestExit();
			});

		application.Run(0.01f);
		thread.join();

		CHECK(frameCount > 0);
		CHECK(frameCount < maxFrameCount);
	}

	TEST_CASE("Exit requested before Run is kept")
	{
		TestApplication application;
		unsigned int frameCount = 0;

		application.update = [&](float) { frameCount++; };
		application.RequestExit();
		application.Run(0.01f);

		CHECK(frameCount == 0);
	}
}
