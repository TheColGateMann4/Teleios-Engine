// saving and loading of timers and coroutines which run registered actions
#include "TestApplication.h"

#include "Assets/AssetFile.h"
#include "Assets/AssetLibrary.h"
#include "Error/ErrorHandler.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneActions.h"
#include "Scene/SceneContent.h"
#include "Scene/SceneFile.h"
#include "Scene/SceneFragment.h"
#include "Scene/Components/SceneActionsComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <limits>

namespace
{
	using Log = std::vector<std::string>;

	Log events;
	bool isGateOpen = false;
	bool isBroken = false;

	Coroutine Door(Scene*, Entity, CoroutineProgress* pProgress)
	{
		if (pProgress->step == 0)
		{
			co_await WaitForSeconds{ pProgress->TakeWait(2.0f) };
			events.push_back("open");
			pProgress->step = 1;
		}

		if (pProgress->step == 1)
		{
			co_await WaitForSeconds{ pProgress->TakeWait(1.0f) };
			events.push_back("close");
			pProgress->step = 2;
		}

		co_await WaitUntil{ []() { return isGateOpen; } };
		events.push_back("done");
	}

	Coroutine Inner(CoroutineProgress* pProgress)
	{
		co_await WaitForSecondsRealtime{ pProgress->TakeWait(2.0f) };
		events.push_back("inner");
	}

	Coroutine Outer(Scene*, Entity, CoroutineProgress* pProgress)
	{
		co_await Inner(pProgress);
		pProgress->step = 1;
		co_await WaitForSeconds{ pProgress->TakeWait(1.0f) };
		events.push_back("outer");
	}

	// waits before its step, also after a load
	Coroutine Warmup(Scene*, Entity, CoroutineProgress* pProgress)
	{
		co_await WaitForSeconds{ 0.5f };
		co_await WaitForSeconds{ pProgress->TakeWait(4.0f) };
		events.push_back("warm");
	}

	struct Actions
	{
		Actions()
		{
			events.clear();
			isGateOpen = false;
			isBroken = false;
			Register();
		}

		~Actions()
		{
			Unregister();
		}

		Actions(const Actions&) = delete;
		Actions& operator=(const Actions&) = delete;

		void Register()
		{
			for (const char* name : { "Test.Ring", "Test.Blink", "Test.Knock" })
				SceneActions::RegisterTimer(name, [name](Scene& scene, Entity owner)
					{ events.push_back(std::string(name).substr(5) + " " + scene.GetDisplayName(owner)); });

			SceneActions::RegisterCoroutine("Test.Door", Door);
			SceneActions::RegisterCoroutine("Test.Outer", Outer);
			SceneActions::RegisterCoroutine("Test.Warmup", Warmup);
			SceneActions::RegisterCoroutine("Test.Broken", [](Scene* pScene, Entity owner, CoroutineProgress* pProgress)
				{
					THROW_INTERNAL_ERROR_IF("broken on purpose", isBroken);
					return Door(pScene, owner, pProgress);
				});
		}

		void Unregister()
		{
			for (const char* name : { "Test.Ring", "Test.Blink", "Test.Knock", "Test.Door", "Test.Outer", "Test.Warmup", "Test.Broken" })
				SceneActions::Unregister(name);
		}
	};

	std::vector<std::byte> Save(const Scene& scene)
	{
		return SceneFile::Save(scene).data;
	}

	// into the empty scene, without issues
	Entity Load(Scene& scene, const std::vector<std::byte>& data, const std::string& name)
	{
		const SceneLoadResult result = SceneFile::Load(scene, data);

		for (const std::string& issue : result.issues)
			MESSAGE(issue);

		CHECK(result.issues.empty());

		const Entity entity = scene.FindEntity(name);
		REQUIRE_FALSE(entity.IsNull());

		return entity;
	}

	// what came out of 'count' updates, which is cleared
	Log Run(Scene& scene, int count, float deltaTime = 0.25f)
	{
		for (int i = 0; i < count; i++)
			scene.UpdateTimersAndCoroutines(deltaTime);

		return std::exchange(events, {});
	}

	size_t CountEntries(const Scene& scene, Entity entity)
	{
		const SceneActionsComponent* component = scene.GetRegistry().TryGet<SceneActionsComponent>(entity);

		return component != nullptr ? component->entries.size() : 0;
	}

	bool Contains(const std::vector<std::byte>& data, std::string_view text)
	{
		const std::string_view all(reinterpret_cast<const char*>(data.data()), data.size());

		return all.find(text) != std::string_view::npos;
	}

	void Replace(std::vector<std::byte>& data, float from, float to)
	{
		const auto bytes = std::bit_cast<std::array<std::byte, 4>>(from);
		const auto found = std::ranges::search(data, bytes);
		REQUIRE_FALSE(found.empty());

		std::memcpy(&*found.begin(), &to, sizeof(to));
	}

	bool Mentions(const std::vector<std::string>& issues, std::string_view text)
	{
		return std::ranges::any_of(issues, [text](const std::string& issue) { return issue.find(text) != std::string::npos; });
	}
}

TEST_SUITE("SceneActions")
{
	TEST_CASE("Loaded timers go on in the steps of the application")
	{
		const Actions actions;

		TestApplication original;
		original.Step(0.0f);

		const Entity owner = original.scene.CreateEntity("bell");
		SceneActions::StartTimeout(original.scene, owner, 1.0f, "Test.Ring");
		SceneActions::StartInterval(original.scene, owner, 1.0f, "Test.Blink");
		SceneActions::StartTimeout(original.scene, owner, 1.0f, "Test.Knock", true);

		for (int i = 0; i < 3; i++)
			original.Step(0.25f);

		const std::vector<std::byte> data = Save(original.scene);

		TestApplication loaded;
		loaded.Step(0.0f);
		CHECK(SceneFile::Load(loaded.scene, data).issues.empty());
		CHECK(events.empty());

		loaded.Step(0.125f);
		CHECK(events.empty());
		loaded.Step(0.125f);
		// of the same moment in the order in which they were started
		CHECK((std::exchange(events, {}) == Log{ "Ring bell", "Blink bell", "Knock bell" }));

		// the interval kept its phase
		loaded.Step(0.75f);
		CHECK(events.empty());
		loaded.Step(0.25f);
		CHECK((std::exchange(events, {}) == Log{ "Blink bell" }));
	}

	TEST_CASE("Loaded timers follow the time scale unless they are realtime")
	{
		const Actions actions;

		Scene original;
		const Entity owner = original.CreateEntity("bell");
		SceneActions::StartTimeout(original, owner, 1.0f, "Test.Ring");
		SceneActions::StartTimeout(original, owner, 1.0f, "Test.Knock", true);
		original.SetTimeScale(0.0f);

		Scene loaded;
		Load(loaded, Save(original), "bell");
		CHECK(loaded.GetTimeScale() == 0.0f);
		CHECK((Run(loaded, 4) == Log{ "Knock bell" }));

		loaded.SetTimeScale(2.0f);
		CHECK((Run(loaded, 2) == Log{ "Ring bell" }));
	}

	TEST_CASE("DestroyAfter is saved without a registered action of the game")
	{
		Scene original;
		const Entity doomed = original.CreateEntity("doomed");
		const TimerHandle handle = original.DestroyAfter(doomed, 1.0f);
		CHECK(original.IsTimerActive(handle));
		CHECK(original.GetTimerScheduler().GetActiveCount() == 1);
		original.UpdateTimersAndCoroutines(0.5f);

		Scene loaded;
		const Entity entity = Load(loaded, Save(original), "doomed");
		loaded.UpdateTimersAndCoroutines(0.25f);
		CHECK(loaded.IsAlive(entity));
		loaded.UpdateTimersAndCoroutines(0.25f);
		CHECK_FALSE(loaded.IsAlive(entity));
	}

	TEST_CASE("Loading and saving without an update gives the same bytes")
	{
		const Actions actions;

		Scene original;
		const Entity owner = original.CreateEntity("hall");
		SceneActions::StartCoroutine(original, owner, "Test.Door");
		SceneActions::StartInterval(original, owner, 2.0f, "Test.Blink", true);
		SceneActions::StartCoroutine(original, owner, "Test.Outer");
		original.DestroyAfter(owner, 100.0f);
		SceneActions::StartCoroutine(original, original.CreateEntity("yard"), "Test.Warmup");
		Run(original, 3);

		const std::vector<std::byte> data = Save(original);
		CHECK(Contains(data, "SceneActions"));

		Scene first;
		Load(first, data, "hall");
		CHECK((Save(first) == data));

		Scene second;
		Load(second, Save(first), "hall");
		CHECK((Save(second) == data));
		CHECK(events.empty());
	}

	TEST_CASE("A coroutine goes on at its step with the rest of its wait")
	{
		const Actions actions;

		Scene original;
		SceneActions::StartCoroutine(original, original.CreateEntity("door"), "Test.Door");
		CHECK(Run(original, 3).empty()); // 1.25 are left

		Scene loaded;
		Load(loaded, Save(original), "door");
		CHECK(Run(loaded, 4).empty());
		CHECK((Run(loaded, 1) == Log{ "open" }));
		CHECK(Run(loaded, 1).empty()); // 0.75 are left

		Scene later;
		Load(later, Save(loaded), "door");
		CHECK(Run(later, 2).empty());
		CHECK((Run(later, 1) == Log{ "close" }));

		// waits until something, which has no rest
		Scene waiting;
		const Entity door = Load(waiting, Save(later), "door");
		CHECK(Run(waiting, 2).empty());
		isGateOpen = true;
		CHECK((Run(waiting, 1) == Log{ "done" }));
		CHECK_FALSE(Contains(Save(waiting), "SceneActions"));
		CHECK(CountEntries(waiting, door) == 1);
	}

	TEST_CASE("The rest of a wait of a child is kept")
	{
		const Actions actions;

		Scene original;
		SceneActions::StartCoroutine(original, original.CreateEntity("nest"), "Test.Outer");
		original.SetTimeScale(0.0f);
		CHECK(Run(original, 6).empty()); // the child waits realtime, 0.5 are left

		Scene loaded;
		Load(loaded, Save(original), "nest");
		loaded.SetTimeScale(1.0f);
		CHECK(Run(loaded, 1).empty());
		CHECK((Run(loaded, 1) == Log{ "inner" }));
		CHECK(Run(loaded, 3).empty());
		CHECK((Run(loaded, 1) == Log{ "outer" }));
	}

	TEST_CASE("A saved rest is not lost before the coroutine takes it")
	{
		const Actions actions;

		Scene original;
		SceneActions::StartCoroutine(original, original.CreateEntity("warm"), "Test.Warmup");
		CHECK(Run(original, 6).empty()); // 3 of 4 are left
		std::vector<std::byte> data = Save(original);

		// loaded and saved while it is still before the wait, twice
		for (int i = 0; i < 2; i++)
		{
			Scene loaded;
			Load(loaded, data, "warm");
			CHECK(Run(loaded, 1).empty());
			data = Save(loaded);
		}

		Scene loaded;
		Load(loaded, data, "warm");
		CHECK(Run(loaded, 13).empty()); // 0.25 of the warm up, which starts counting in the first update, and 3
		CHECK((Run(loaded, 1) == Log{ "warm" }));

		// a rest belongs to its step
		CoroutineProgress progress;
		progress.savedWait = 3.0f;
		progress.step = 1;
		CHECK(progress.TakeWait(5.0f) == 5.0f);
		progress.step = 0;
		CHECK(progress.TakeWait(5.0f) == 5.0f);
	}

	TEST_CASE("What is over is not saved and doesn't pile up")
	{
		const Actions actions;

		Scene scene;
		const Entity owner = scene.CreateEntity("busy");

		const std::vector<std::byte> before = Save(scene);
		CHECK_FALSE(Contains(before, "SceneActions"));

		scene.CancelTimer(SceneActions::StartTimeout(scene, owner, 1.0f, "Test.Ring"));
		scene.StopCoroutine(SceneActions::StartCoroutine(scene, owner, "Test.Door"));
		SceneActions::StartTimeout(scene, owner, 0.0f, "Test.Ring");
		Run(scene, 1);

		CHECK((Save(scene) == before));

		for (int i = 0; i < 500; i++)
		{
			SceneActions::StartTimeout(scene, owner, 0.1f, "Test.Ring");
			Run(scene, 1);
		}

		CHECK(CountEntries(scene, owner) <= 8);
		CHECK((Save(scene) == before));

		// also while some go on
		for (int i = 0; i < 100; i++)
		{
			SceneActions::StartTimeout(scene, owner, 1000.0f, "Test.Ring");
			SceneActions::StartTimeout(scene, owner, 0.1f, "Test.Ring");
			Run(scene, 1, 0.125f);
		}

		CHECK(CountEntries(scene, owner) <= 210);
		CHECK(scene.GetTimerScheduler().GetActiveCounts().at(owner) == 100);
	}

	TEST_CASE("Actions which are not registered are kept and saved unchanged")
	{
		Actions actions;

		Scene original;
		const Entity owner = original.CreateEntity("vault");
		SceneActions::StartTimeout(original, owner, 5.0f, "Test.Ring");
		original.DestroyAfter(owner, 10.0f);
		SceneActions::StartInterval(original, owner, 2.0f, "Test.Blink", true);
		SceneActions::StartCoroutine(original, owner, "Test.Door");
		Run(original, 2);
		const std::vector<std::byte> data = Save(original);

		actions.Unregister();

		Scene editor;
		const SceneLoadResult result = SceneFile::Load(editor, data);
		CHECK(result.issues.size() == 3);
		CHECK(Mentions(result.issues, "Test.Ring"));
		CHECK(Mentions(result.issues, "Test.Door"));

		const Entity kept = editor.FindEntity("vault");
		CHECK(CountEntries(editor, kept) == 4);
		CHECK(editor.GetTimerScheduler().GetActiveCount() == 1);
		CHECK((Save(editor) == data));

		// also through capture, restore and duplicate
		const Entity roots[] = { kept };
		const SceneFragment fragment = SceneFragment::Capture(editor, roots);
		CHECK(fragment.GetIssues().empty());

		editor.DestroyEntity(kept);
		const SceneLoadResult restored = fragment.Restore(editor);
		CHECK((Save(editor) == data));

		const SceneLoadResult copy = fragment.Duplicate(editor);
		REQUIRE(copy.roots.size() == 1);
		CHECK(CountEntries(editor, copy.roots.front()) == 4);

		actions.Register();

		Scene game;
		Load(game, data, "vault");
		CHECK((Run(game, 18) == Log{ "Blink vault", "open", "close", "Blink vault", "Ring vault" }));
	}

	TEST_CASE("Timers and coroutines of functions without a name are reported")
	{
		const Actions actions;

		Scene scene;
		CoroutineProgress idle;
		const Entity owner = scene.CreateEntity("lamp");
		scene.SetTimeout(owner, 1.0f, []() {});
		scene.SetInterval(owner, 1.0f, []() {});
		scene.StartCoroutine(owner, Warmup(&scene, owner, &idle));
		SceneActions::StartTimeout(scene, owner, 1.0f, "Test.Ring");

		SceneSaveResult saved = SceneFile::Save(scene);
		REQUIRE(saved.issues.size() == 2);
		CHECK(saved.issues[0].find("lamp: 2 timers") != std::string::npos);
		CHECK(saved.issues[1].find("lamp: 1 coroutines") != std::string::npos);

		scene.SetTimeout(1.0f, []() {});
		saved = SceneFile::Save(scene);
		REQUIRE(saved.issues.size() == 3);
		CHECK(saved.issues[2].find("The scene: 1 timers") != std::string::npos);

		// only a whole scene has those without an owner
		CHECK(Prefab::CreateFromEntity(scene, owner).issues.size() == 2);
	}

	TEST_CASE("Prefabs, restored fragments and copies start with the time which was left")
	{
		const Actions actions;

		Scene scene;
		const Entity root = scene.CreateEntity("trap");
		const Entity child = scene.CreateEntity("spike");
		scene.SetParent(child, root);
		const TimerHandle handle = SceneActions::StartTimeout(scene, child, 1.0f, "Test.Ring");
		SceneActions::StartCoroutine(scene, root, "Test.Door");
		Run(scene, 2);

		const std::shared_ptr<Prefab> prefab = Prefab::CreateFromEntity(scene, root).prefab;
		const Entity roots[] = { root };
		const SceneFragment fragment = SceneFragment::Capture(scene, roots);

		scene.DestroyEntity(root);
		CHECK_FALSE(scene.IsTimerActive(handle));
		CHECK(Run(scene, 8).empty());

		CHECK(fragment.Restore(scene).issues.empty());
		CHECK(Run(scene, 1).empty());
		CHECK((Run(scene, 1) == Log{ "Ring spike" }));
		CHECK(Run(scene, 3).empty());
		CHECK((Run(scene, 1) == Log{ "open" }));

		Scene other;
		CHECK(prefab->Instantiate(other, {}).issues.empty());
		CHECK(fragment.Duplicate(other).issues.empty());
		CHECK(Run(other, 1).empty());
		CHECK(Run(other, 1).size() == 2);
		CHECK(Run(other, 4).size() == 2);
	}

	TEST_CASE("A scene which is created in steps starts its actions")
	{
		const Actions actions;

		Scene original;
		for (const char* name : { "first", "second" })
		{
			const Entity entity = original.CreateEntity(name);
			SceneActions::StartTimeout(original, entity, 1.0f, "Test.Ring");
			SceneActions::StartCoroutine(original, entity, "Test.Door");
		}

		Run(original, 2);

		const std::filesystem::path path = std::filesystem::temp_directory_path() / "teleios_scene_actions";
		std::filesystem::create_directories(path);

		AssetInfo info;
		info.id = AssetId(std::uint64_t{ 0x61u });
		info.type = AssetType::Scene;
		info.path = "Assets/Scenes/actions.scene";
		info.fileName = info.id.ToString();
		AssetFile::Write(path / info.fileName, info.type, SceneFile::version, Save(original));
		AssetIndex::Save(path, std::vector<AssetInfo>{ info });

		{
			const AssetLibrary library(path);
			Scene scene;
			SceneLoadContext context;
			context.assets = &library;

			const std::unique_ptr<SceneCreation> creation = SceneCreation::FromAsset(scene, info.id, context);

			while (!creation->Step(0.0))
				;

			CHECK(creation->GetResult().issues.empty());
			CHECK(Run(scene, 1).empty());
			CHECK((Run(scene, 1) == Log{ "Ring first", "Ring second" }));
			CHECK((Run(scene, 4) == Log{ "open", "open" }));
		}

		std::error_code error;
		std::filesystem::remove_all(path, error);
	}

	TEST_CASE("Actions may destroy their owner and everything")
	{
		const Actions actions;

		static TimerHandle self;
		SceneActions::RegisterTimer("Test.Destroy", [](Scene& scene, Entity owner)
			{
				scene.DestroyEntity(owner);
				events.push_back("destroyed");
			});
		SceneActions::RegisterTimer("Test.Clear", [](Scene& scene, Entity)
			{
				scene.RemoveAllEntities(nullptr);
				events.push_back("cleared");
			});
		SceneActions::RegisterTimer("Test.Cancel", [](Scene& scene, Entity owner)
			{
				scene.CancelTimer(self);
				events.push_back("cancelled");
				CHECK_FALSE(Contains(Save(scene), "Test.Cancel"));
				SceneActions::StartTimeout(scene, owner, 0.0f, "Test.Ring");
			});

		// a lambda which is a coroutine itself lives as long as its coroutine, also when it is removed
		SceneActions::RegisterCoroutine("Test.Lambda", [text = std::string("a text which is too long to be stored in place")]
			(Scene* pScene, Entity owner, CoroutineProgress*) -> Coroutine
			{
				co_await WaitForNextFrame{};
				events.push_back(text);
				pScene->DestroyEntity(owner);
				co_await WaitForNextFrame{};
				events.push_back("never");
			});

		{
			Scene scene;
			const Entity first = scene.CreateEntity("first");
			SceneActions::StartInterval(scene, first, 0.25f, "Test.Destroy");
			SceneActions::StartCoroutine(scene, scene.CreateEntity("second"), "Test.Lambda");
			SceneActions::Unregister("Test.Lambda");

			const Log log = Run(scene, 3);
			CHECK((log == Log{ "destroyed", "a text which is too long to be stored in place" }));

			const Entity third = scene.CreateEntity("third");
			self = SceneActions::StartInterval(scene, third, 0.25f, "Test.Cancel");
			CHECK((Run(scene, 3) == Log{ "cancelled", "Ring third" }));

			SceneActions::StartInterval(scene, third, 0.25f, "Test.Clear");
			SceneActions::StartTimeout(scene, third, 0.25f, "Test.Ring");
			CHECK((Run(scene, 3) == Log{ "cleared" }));

			// destroyed with what is active
			const Entity last = scene.CreateEntity("last");
			SceneActions::StartCoroutine(scene, last, "Test.Outer");
			SceneActions::StartTimeout(scene, last, 1.0f, "Test.Ring");
		}

		for (const char* name : { "Test.Destroy", "Test.Clear", "Test.Cancel" })
			SceneActions::Unregister(name);
	}

	TEST_CASE("A coroutine goes on after its component was removed")
	{
		const Actions actions;

		Scene scene;
		const Entity owner = scene.CreateEntity("door");
		const CoroutineHandle handle = SceneActions::StartCoroutine(scene, owner, "Test.Door");
		scene.GetRegistry().Remove<SceneActionsComponent>(owner);

		CHECK((Run(scene, 8) == Log{ "open" }));
		CHECK(scene.IsCoroutineRunning(handle));

		// it is none of those which are saved anymore
		CHECK(Mentions(SceneFile::Save(scene).issues, "1 coroutines"));
		CHECK(scene.StopCoroutine(handle));
	}

	TEST_CASE("Starting needs a living owner and a registered action")
	{
		const Actions actions;

		Scene scene;
		const Entity owner = scene.CreateEntity("owner");
		const Entity dead = scene.CreateEntity("dead");
		scene.DestroyEntity(dead);

		for (const Entity entity : { Entity{}, dead })
		{
			CHECK_THROWS_AS(SceneActions::StartTimeout(scene, entity, 1.0f, "Test.Ring"), ErrorHandler::Exception);
			CHECK_THROWS_AS(SceneActions::StartCoroutine(scene, entity, "Test.Door"), ErrorHandler::Exception);
		}

		CHECK_THROWS_AS(SceneActions::StartTimeout(scene, owner, 1.0f, "Test.Nothing"), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::StartTimeout(scene, owner, 1.0f, "Test.Door"), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::StartCoroutine(scene, owner, "Test.Ring"), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::StartTimeout(scene, owner, -1.0f, "Test.Ring"), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::StartInterval(scene, owner, 0.0f, "Test.Ring"), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::RegisterTimer("", [](Scene&, Entity) {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::RegisterTimer("Test.Door", [](Scene&, Entity) {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::RegisterCoroutine("DestroyEntity", Door), ErrorHandler::Exception);
		CHECK_THROWS_AS(SceneActions::Unregister("DestroyEntity"), ErrorHandler::Exception);

		CHECK(scene.GetTimerScheduler().GetActiveCount() == 0);
		CHECK(CountEntries(scene, owner) == 0);
	}

	TEST_CASE("A coroutine which can't be made is reported and kept")
	{
		const Actions actions;

		Scene original;
		SceneActions::StartCoroutine(original, original.CreateEntity("door"), "Test.Broken");
		const std::vector<std::byte> data = Save(original);

		isBroken = true;

		Scene loaded;
		const SceneLoadResult result = SceneFile::Load(loaded, data);
		REQUIRE(result.issues.size() == 1);
		CHECK(result.issues[0].find("broken on purpose") != std::string::npos);
		CHECK(loaded.GetCoroutineScheduler().GetActiveCount() == 0);
		CHECK((Save(loaded) == data));
	}

	TEST_CASE("Values of damaged files don't reach the schedulers")
	{
		const Actions actions;

		Scene original;
		const Entity owner = original.CreateEntity("clock");
		SceneActions::StartTimeout(original, owner, 123.5f, "Test.Ring");
		SceneActions::StartInterval(original, owner, 7.25f, "Test.Blink");
		const std::vector<std::byte> data = Save(original);

		for (const float time : { -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
		{
			std::vector<std::byte> damaged = data;
			Replace(damaged, 123.5f, time);

			Scene loaded;
			// besides that of the reader, if it refuses the value already
			CHECK(Mentions(SceneFile::Load(loaded, damaged).issues, "Test.Ring"));
			CHECK(loaded.GetTimerScheduler().GetActiveCount() == 1);
		}

		// the first one is the time until the next one fires, the second the interval
		std::vector<std::byte> damaged = data;
		Replace(damaged, 7.25f, 1.0f);
		Replace(damaged, 7.25f, 1e-30f);

		Scene loaded;
		CHECK(SceneFile::Load(loaded, damaged).issues.size() == 1);
		CHECK(loaded.GetTimerScheduler().GetActiveCount() == 1);
	}

	TEST_CASE("Cut off and flipped data of actions never gives half a scene")
	{
		const Actions actions;

		Scene original;
		const Entity owner = original.CreateEntity("clock");
		SceneActions::StartTimeout(original, owner, 1.0f, "Test.Ring");
		SceneActions::StartInterval(original, owner, 2.0f, "Test.Blink");
		SceneActions::StartCoroutine(original, owner, "Test.Door");
		const std::vector<std::byte> data = Save(original);

		Scene scene;
		scene.UpdateHeadless();
		const size_t count = scene.GetRegistry().GetEntityCount();

		const auto tryLoad = [&](std::span<const std::byte> damaged)
			{
				bool isLoaded = false;

				try
				{
					const SceneLoadResult result = SceneFile::Load(scene, damaged);
					isLoaded = true;

					Run(scene, 1, 0.001f);
					SceneFile::Save(scene);

					for (const Entity entity : result.roots)
						scene.DestroyEntity(entity);
				}
				catch (const ErrorHandler::Exception&)
				{
					CHECK_FALSE(isLoaded);
				}

				scene.UpdateHeadless();
				REQUIRE(scene.GetRegistry().GetEntityCount() == count);
				REQUIRE(scene.GetTimerScheduler().GetActiveCount() == 0);
				REQUIRE(scene.GetCoroutineScheduler().GetActiveCount() == 0);

				return isLoaded;
			};

		for (size_t length = 0; length < data.size(); length++)
		{
			CAPTURE(length);
			CHECK_FALSE(tryLoad(std::span(data).first(length)));
		}

		size_t loadedCount = 0;

		for (size_t i = 0; i < data.size(); i++)
			for (const unsigned int mask : { 0x01u, 0x80u, 0xFFu })
			{
				CAPTURE(i);
				CAPTURE(mask);

				std::vector<std::byte> damaged = data;
				damaged[i] ^= static_cast<std::byte>(mask);

				if (tryLoad(damaged))
					loadedCount++;
			}

		MESSAGE(data.size() << " bytes, " << loadedCount << " of " << 3 * data.size() << " flips gave a scene");
	}

	TEST_CASE("SceneActionTiming" * doctest::skip())
	{
		constexpr int count = 10000;

		const auto measure = [](const std::string& name, const std::function<void(Scene&, Entity)>& start)
			{
				Scene scene;
				std::vector<Entity> entities;

				for (int i = 0; i < count; i++)
					entities.push_back(scene.CreateEntity("shell"));

				const auto begin = std::chrono::steady_clock::now();

				for (const Entity entity : entities)
					start(scene, entity);

				const auto started = std::chrono::steady_clock::now();
				const size_t size = SceneFile::Save(scene).data.size();
				const auto saved = std::chrono::steady_clock::now();

				MESSAGE(name << ": " << std::chrono::duration<double, std::micro>(started - begin).count() / count << " us for each call, save "
					<< std::chrono::duration<double, std::milli>(saved - started).count() << " ms, " << size << " bytes");
			};

		for (int run = 0; run < 2; run++)
		{
			measure("SetTimeout", [](Scene& scene, Entity entity) { scene.SetTimeout(entity, 10.0f, [&scene, entity]() { scene.DestroyEntity(entity); }); });
			measure("DestroyAfter", [](Scene& scene, Entity entity) { scene.DestroyAfter(entity, 10.0f); });
		}
	}
}
