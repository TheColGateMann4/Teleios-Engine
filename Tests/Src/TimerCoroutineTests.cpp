// timers, coroutines, scene resize, and headless frame stage ordering
#include "TestApplication.h"

#include "Error/ErrorHandler.h"
#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	struct ScopeCounter
	{
		int* pDestroyedCount = nullptr;

		~ScopeCounter()
		{
			if (pDestroyedCount != nullptr)
				(*pDestroyedCount)++;
		}
	};

	Coroutine MakePrefixAndNextFrameCoroutine(std::vector<std::string>* pEvents)
	{
		pEvents->push_back("prefix");
		co_await WaitForNextFrame{};
		pEvents->push_back("frame1");
		co_await WaitForNextFrame{};
		pEvents->push_back("frame2");
	}

	Coroutine MakeImmediateCoroutine(std::vector<std::string>* pEvents)
	{
		pEvents->push_back("immediate");
		co_return;
	}

	Coroutine MakeSecondsAndRealtimeCoroutine(std::vector<std::string>* pEvents)
	{
		co_await WaitForSeconds{ 1.0f };
		pEvents->push_back("scaled");
		co_await WaitForSecondsRealtime{ 0.5f };
		pEvents->push_back("realtime");
	}

	Coroutine MakeRealtimeOnlyCoroutine(std::vector<std::string>* pEvents)
	{
		co_await WaitForSecondsRealtime{ 0.5f };
		pEvents->push_back("realtime");
	}

	Coroutine MakeFixedUpdateLoopCoroutine(std::vector<std::string>* pEvents, const bool* pKeepRunning)
	{
		while (*pKeepRunning)
		{
			co_await WaitForFixedUpdate{};
			if (*pKeepRunning)
				pEvents->push_back("fixed coroutine");
		}
	}

	Coroutine MakeEndOfFrameCoroutine(std::vector<std::string>* pEvents)
	{
		co_await WaitForEndOfFrame{};
		pEvents->push_back("end of frame coroutine");
	}

	Coroutine MakeWaitUntilAndWhileCoroutine(std::vector<std::string>* pEvents, const bool* pReady, const bool* pBusy)
	{
		co_await WaitUntil{ [pReady]() { return *pReady; } };
		pEvents->push_back("after until");
		co_await WaitWhile{ [pBusy]() { return *pBusy; } };
		pEvents->push_back("after while");
	}

	Coroutine MakeLeafChildCoroutine(std::vector<std::string>* pEvents, int* pDestroyedCount)
	{
		ScopeCounter tracker{ pDestroyedCount };
		pEvents->push_back("leaf start");
		co_await WaitForNextFrame{};
		pEvents->push_back("leaf end");
	}

	Coroutine MakeMiddleChildCoroutine(std::vector<std::string>* pEvents, int* pDestroyedCount)
	{
		ScopeCounter tracker{ pDestroyedCount };
		pEvents->push_back("mid start");
		co_await MakeLeafChildCoroutine(pEvents, pDestroyedCount);
		pEvents->push_back("mid after leaf");
		co_await WaitForNextFrame{};
		pEvents->push_back("mid end");
	}

	Coroutine MakeThreeLevelParentCoroutine(std::vector<std::string>* pEvents, int* pDestroyedCount)
	{
		ScopeCounter tracker{ pDestroyedCount };
		pEvents->push_back("root start");
		co_await MakeMiddleChildCoroutine(pEvents, pDestroyedCount);
		pEvents->push_back("root end");
	}

	Coroutine MakeThrowingChildCoroutine(bool throwAfterYield)
	{
		if (throwAfterYield)
			co_await WaitForNextFrame{};

		throw std::runtime_error("child failure");
	}

	Coroutine MakeCatchingParentCoroutine(std::string* pCaughtMessage, bool* pResumedAfterCatch, bool throwAfterYield)
	{
		try
		{
			co_await MakeThrowingChildCoroutine(throwAfterYield);
		}
		catch (const std::runtime_error& error)
		{
			*pCaughtMessage = error.what();
		}

		*pResumedAfterCatch = true;
	}

	Coroutine MakeUncaughtParentCoroutine(bool throwAfterYield)
	{
		co_await MakeThrowingChildCoroutine(throwAfterYield);
	}

	Coroutine MakeSelfStoppingCoroutine(Scene* pScene, CoroutineHandle* pSelfHandle, std::vector<std::string>* pEvents, int* pDestroyedCount)
	{
		ScopeCounter tracker{ pDestroyedCount };
		pEvents->push_back("start");
		co_await WaitForNextFrame{};
		pEvents->push_back("stopping self");
		pScene->StopCoroutine(*pSelfHandle);
		co_await WaitForNextFrame{};
		pEvents->push_back("unreachable");
	}

	Coroutine MakeOwnedLifetimeCoroutine(std::vector<std::string>* pEvents, int* pDestroyedCount)
	{
		ScopeCounter tracker{ pDestroyedCount };
		co_await MakeMiddleChildCoroutine(pEvents, pDestroyedCount);
	}

	Coroutine MakeSingleNormalFrameCoroutine(std::vector<std::string>* pEvents)
	{
		co_await WaitForNextFrame{};
		pEvents->push_back("normal coroutine");
	}

	Coroutine MakeInvalidSecondsCoroutine(float seconds)
	{
		co_await WaitForSeconds{ seconds };
	}

	Coroutine MakeInvalidRealtimeSecondsCoroutine(float seconds)
	{
		co_await WaitForSecondsRealtime{ seconds };
	}

	Coroutine MakeInvalidWaitUntilCoroutine()
	{
		co_await WaitUntil{ {} };
	}

	Coroutine MakeInvalidWaitWhileCoroutine()
	{
		co_await WaitWhile{ {} };
	}
}

TEST_SUITE("Timers")
{
	TEST_CASE("SetTimeout fires once after delay and zero-delay fires next tick")
	{
		TimerScheduler scheduler;
		int count = 0;
		int zeroCount = 0;

		const TimerHandle timedHandle = scheduler.SetTimeout(0.5f, [&]() { count++; });
		const TimerHandle zeroHandle = scheduler.SetTimeout(0.0f, [&]() { zeroCount++; });

		CHECK_FALSE(timedHandle.IsNull());
		CHECK_FALSE(zeroHandle.IsNull());
		CHECK(scheduler.IsActive(timedHandle));
		CHECK(scheduler.IsActive(zeroHandle));
		CHECK(count == 0);
		CHECK(zeroCount == 0);

		scheduler.Update(0.25f, 0.25f);
		CHECK(zeroCount == 1);
		CHECK_FALSE(scheduler.IsActive(zeroHandle));
		CHECK(count == 0);
		CHECK(scheduler.IsActive(timedHandle));

		scheduler.Update(0.25f, 0.25f);
		CHECK(count == 1);
		CHECK_FALSE(scheduler.IsActive(timedHandle));
		CHECK(scheduler.GetActiveCount() == 0);

		scheduler.Update(1.0f, 1.0f);
		CHECK(count == 1);
		CHECK(zeroCount == 1);
	}

	TEST_CASE("SetInterval preserves remainder and fires multiple times in a large step")
	{
		TimerScheduler scheduler;
		int fireCount = 0;

		const TimerHandle handle = scheduler.SetInterval(0.25f, [&]() { fireCount++; });
		CHECK(scheduler.IsActive(handle));

		// 0.625 = 2 * 0.25 + 0.125 remainder
		scheduler.Update(0.625f, 0.625f);
		CHECK(fireCount == 2);

		// remaining 0.125 completes with another 0.125
		scheduler.Update(0.125f, 0.125f);
		CHECK(fireCount == 3);
	}

	TEST_CASE("Scaled vs realtime timers under timeScale = 0")
	{
		Scene scene;
		int scaledCount = 0;
		int realtimeCount = 0;

		scene.SetTimeScale(0.0f);
		CHECK(scene.GetTimeScale() == 0.0f);

		scene.SetTimeout(0.5f, [&]() { scaledCount++; }, false);
		scene.SetTimeout(0.5f, [&]() { realtimeCount++; }, true);

		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(scaledCount == 0);
		CHECK(realtimeCount == 1);

		scene.SetTimeScale(0.5f);
		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(scaledCount == 0);

		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(scaledCount == 1);
	}

	TEST_CASE("Cancel, CancelAll, and self-cancellation inside callback")
	{
		TimerScheduler scheduler;
		int cancelledCount = 0;
		int selfCancelCount = 0;
		int survivorCount = 0;

		const TimerHandle cancelledHandle = scheduler.SetTimeout(0.25f, [&]() { cancelledCount++; });
		CHECK(scheduler.Cancel(cancelledHandle));
		CHECK_FALSE(scheduler.Cancel(cancelledHandle));
		CHECK_FALSE(scheduler.Cancel(TimerHandle{}));
		CHECK_FALSE(scheduler.IsActive(cancelledHandle));

		TimerHandle selfHandle;
		selfHandle = scheduler.SetInterval(0.25f, [&]()
			{
				selfCancelCount++;
				scheduler.Cancel(selfHandle);
			});

		scheduler.SetTimeout(0.5f, [&]() { survivorCount++; });

		// large step would fire interval twice if self-cancel did not stop it
		scheduler.Update(0.625f, 0.625f);
		CHECK(cancelledCount == 0);
		CHECK(selfCancelCount == 1);
		CHECK(survivorCount == 1);
		CHECK_FALSE(scheduler.IsActive(selfHandle));
		CHECK(scheduler.GetActiveCount() == 0);

		int clearedCount = 0;
		scheduler.SetTimeout(0.25f, [&]() { clearedCount++; });
		scheduler.SetInterval(0.25f, [&]() { clearedCount++; });
		CHECK(scheduler.GetActiveCount() == 2);
		scheduler.CancelAll();
		CHECK(scheduler.GetActiveCount() == 0);
		scheduler.Update(1.0f, 1.0f);
		CHECK(clearedCount == 0);
	}

	TEST_CASE("Adding a timer inside a callback defers it until the next tick")
	{
		TimerScheduler scheduler;
		std::vector<std::string> events;

		scheduler.SetTimeout(0.0f, [&]()
			{
				events.push_back("first");
				scheduler.SetTimeout(0.0f, [&]()
					{
						events.push_back("second");
					});
			});

		scheduler.Update(0.016f, 0.016f);
		CHECK(events == std::vector<std::string>{ "first" });

		scheduler.Update(0.016f, 0.016f);
		CHECK(events == std::vector<std::string>{ "first", "second" });
	}

	TEST_CASE("Entity-owned timers cancel on DestroyEntity and cascade to children")
	{
		Scene scene;
		const Entity parent = scene.CreateEntity("Parent");
		const Entity child = scene.CreateEntity("Child");
		const Entity grandchild = scene.CreateEntity("Grandchild");
		const Entity unrelated = scene.CreateEntity("Unrelated");

		scene.SetParent(child, parent);
		scene.SetParent(grandchild, child);

		int parentFired = 0;
		int childFired = 0;
		int grandchildFired = 0;
		int unrelatedFired = 0;

		const TimerHandle hParent = scene.SetTimeout(parent, 0.25f, [&]() { parentFired++; });
		const TimerHandle hChild = scene.SetTimeout(child, 0.25f, [&]() { childFired++; });
		const TimerHandle hGrandchild = scene.SetInterval(grandchild, 0.25f, [&]() { grandchildFired++; });
		const TimerHandle hUnrelated = scene.SetTimeout(unrelated, 0.25f, [&]() { unrelatedFired++; });

		scene.DestroyEntity(parent);

		CHECK_FALSE(scene.IsTimerActive(hParent));
		CHECK_FALSE(scene.IsTimerActive(hChild));
		CHECK_FALSE(scene.IsTimerActive(hGrandchild));
		CHECK(scene.IsTimerActive(hUnrelated));

		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(parentFired == 0);
		CHECK(childFired == 0);
		CHECK(grandchildFired == 0);
		CHECK(unrelatedFired == 1);
	}

	TEST_CASE("Scene::DestroyAfter destroys entity after delay")
	{
		Scene scene;
		const Entity doomed = scene.CreateEntity("Doomed");
		const Entity child = scene.CreateEntity("Child");
		scene.SetParent(child, doomed);

		const TimerHandle handle = scene.DestroyAfter(doomed, 0.5f);
		CHECK(scene.IsTimerActive(handle));
		CHECK(scene.IsAlive(doomed));
		CHECK(scene.IsAlive(child));

		scene.UpdateTimersAndCoroutines(0.25f);
		CHECK(scene.IsAlive(doomed));

		scene.UpdateTimersAndCoroutines(0.25f);
		CHECK_FALSE(scene.IsAlive(doomed));
		CHECK_FALSE(scene.IsAlive(child));
		CHECK_FALSE(scene.IsTimerActive(handle));
	}

	TEST_CASE("Invalid timer and timeScale arguments throw")
	{
		TimerScheduler scheduler;
		Scene scene;
		const float nanValue = std::numeric_limits<float>::quiet_NaN();
		const float infValue = std::numeric_limits<float>::infinity();

		CHECK_THROWS_AS(scheduler.SetTimeout(0.1f, {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetTimeout(-0.1f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetTimeout(nanValue, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetTimeout(infValue, []() {}), ErrorHandler::Exception);

		CHECK_THROWS_AS(scheduler.SetInterval(0.1f, {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetInterval(0.0f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetInterval(-1.0f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetInterval(nanValue, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scheduler.SetInterval(infValue, []() {}), ErrorHandler::Exception);

		CHECK_THROWS_AS(scene.SetTimeScale(-0.5f), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetTimeScale(nanValue), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetTimeScale(infValue), ErrorHandler::Exception);

		const Entity dead = scene.CreateEntity("Dead");
		scene.DestroyEntity(dead);

		CHECK_THROWS_AS(scene.SetTimeout(Entity{}, 0.1f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetTimeout(dead, 0.1f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetInterval(Entity{}, 0.1f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.SetInterval(dead, 0.1f, []() {}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.DestroyAfter(Entity{}, 0.1f), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.DestroyAfter(dead, 0.1f), ErrorHandler::Exception);
	}
}

TEST_SUITE("Coroutines")
{
	TEST_CASE("Synchronous prefix, immediate completion, and WaitForNextFrame")
	{
		Scene scene;
		std::vector<std::string> events;

		const CoroutineHandle immediateHandle = scene.StartCoroutine(MakeImmediateCoroutine(&events));
		CHECK_FALSE(immediateHandle.IsNull());
		CHECK_FALSE(scene.IsCoroutineRunning(immediateHandle));
		CHECK(events == std::vector<std::string>{ "immediate" });

		events.clear();
		const CoroutineHandle handle = scene.StartCoroutine(MakePrefixAndNextFrameCoroutine(&events));
		CHECK(scene.IsCoroutineRunning(handle));
		CHECK(events == std::vector<std::string>{ "prefix" });

		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK(scene.IsCoroutineRunning(handle));
		CHECK(events == std::vector<std::string>{ "prefix", "frame1" });

		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK_FALSE(scene.IsCoroutineRunning(handle));
		CHECK(events == std::vector<std::string>{ "prefix", "frame1", "frame2" });
		CHECK(scene.GetCoroutineScheduler().GetActiveCount() == 0);
	}

	TEST_CASE("WaitForSeconds vs WaitForSecondsRealtime under timeScale 0 and 0.5")
	{
		Scene scene;
		std::vector<std::string> scaledEvents;
		std::vector<std::string> realtimeEvents;

		scene.SetTimeScale(0.0f);
		const CoroutineHandle hScaled = scene.StartCoroutine(MakeSecondsAndRealtimeCoroutine(&scaledEvents));
		const CoroutineHandle hRealtime = scene.StartCoroutine(MakeRealtimeOnlyCoroutine(&realtimeEvents));

		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(scaledEvents.empty());
		CHECK(realtimeEvents == std::vector<std::string>{ "realtime" });
		CHECK_FALSE(scene.IsCoroutineRunning(hRealtime));
		CHECK(scene.IsCoroutineRunning(hScaled));

		scene.SetTimeScale(0.5f);
		scene.UpdateTimersAndCoroutines(1.0f);
		CHECK(scaledEvents.empty());

		// second 1.0f step at 0.5x reaches 1.0s scaled
		scene.UpdateTimersAndCoroutines(1.0f);
		CHECK(scaledEvents == std::vector<std::string>{ "scaled" });
		CHECK(scene.IsCoroutineRunning(hScaled));

		// WaitForSecondsRealtime(0.5f) uses unscaled deltaTime (0.5f) regardless of timeScale 0.5
		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(scaledEvents == std::vector<std::string>{ "scaled", "realtime" });
		CHECK_FALSE(scene.IsCoroutineRunning(hScaled));
	}

	TEST_CASE("WaitForFixedUpdate and WaitForEndOfFrame only resume on their stage")
	{
		Scene scene;
		std::vector<std::string> events;
		bool keepRunning = true;

		const CoroutineHandle hFixed = scene.StartCoroutine(MakeFixedUpdateLoopCoroutine(&events, &keepRunning));
		const CoroutineHandle hEnd = scene.StartCoroutine(MakeEndOfFrameCoroutine(&events));

		scene.UpdateTimersAndCoroutines(0.5f);
		CHECK(events.empty());

		scene.UpdateFixedCoroutines(0.02f);
		CHECK(events == std::vector<std::string>{ "fixed coroutine" });
		CHECK(scene.IsCoroutineRunning(hFixed));
		CHECK(scene.IsCoroutineRunning(hEnd));

		scene.UpdateEndOfFrameCoroutines();
		CHECK(events == std::vector<std::string>{ "fixed coroutine", "end of frame coroutine" });
		CHECK_FALSE(scene.IsCoroutineRunning(hEnd));

		keepRunning = false;
		scene.UpdateFixedCoroutines(0.02f);
		CHECK_FALSE(scene.IsCoroutineRunning(hFixed));
	}

	TEST_CASE("WaitUntil and WaitWhile poll predicates each normal update")
	{
		Scene scene;
		std::vector<std::string> events;
		bool ready = false;
		bool busy = true;

		const CoroutineHandle handle = scene.StartCoroutine(MakeWaitUntilAndWhileCoroutine(&events, &ready, &busy));

		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK(events.empty());

		ready = true;
		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK(events == std::vector<std::string>{ "after until" });
		CHECK(scene.IsCoroutineRunning(handle));

		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK(events == std::vector<std::string>{ "after until" });

		busy = false;
		scene.UpdateTimersAndCoroutines(0.016f);
		CHECK(events == std::vector<std::string>{ "after until", "after while" });
		CHECK_FALSE(scene.IsCoroutineRunning(handle));
	}

	TEST_CASE("Nested co_await 2 and 3 levels deep")
	{
		Scene scene;

		// 2 levels deep: mid -> leaf
		{
			std::vector<std::string> events;
			int destroyed = 0;

			const CoroutineHandle handle = scene.StartCoroutine(MakeMiddleChildCoroutine(&events, &destroyed));
			CHECK(events == std::vector<std::string>{ "mid start", "leaf start" });
			CHECK(scene.IsCoroutineRunning(handle));

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "mid start", "leaf start", "leaf end", "mid after leaf" });
			CHECK(destroyed == 1);
			CHECK(scene.IsCoroutineRunning(handle));

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "mid start", "leaf start", "leaf end", "mid after leaf", "mid end" });
			CHECK(destroyed == 2);
			CHECK_FALSE(scene.IsCoroutineRunning(handle));
		}

		// 3 levels deep: root -> mid -> leaf
		{
			std::vector<std::string> events;
			int destroyed = 0;

			const CoroutineHandle handle = scene.StartCoroutine(MakeThreeLevelParentCoroutine(&events, &destroyed));
			CHECK(events == std::vector<std::string>{ "root start", "mid start", "leaf start" });

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "root start", "mid start", "leaf start", "leaf end", "mid after leaf" });
			CHECK(destroyed == 1);

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "root start", "mid start", "leaf start", "leaf end", "mid after leaf", "mid end", "root end" });
			CHECK(destroyed == 3);
			CHECK_FALSE(scene.IsCoroutineRunning(handle));
		}
	}

	TEST_CASE("Exception propagation from child caught in parent and uncaught rethrown from root")
	{
		Scene scene;

		// caught immediately during StartCoroutine
		{
			std::string caught;
			bool resumed = false;
			const CoroutineHandle handle = scene.StartCoroutine(MakeCatchingParentCoroutine(&caught, &resumed, false));
			CHECK(caught == "child failure");
			CHECK(resumed);
			CHECK_FALSE(scene.IsCoroutineRunning(handle));
		}

		// caught after child yields a frame
		{
			std::string caught;
			bool resumed = false;
			const CoroutineHandle handle = scene.StartCoroutine(MakeCatchingParentCoroutine(&caught, &resumed, true));
			CHECK(caught.empty());
			CHECK_FALSE(resumed);
			CHECK(scene.IsCoroutineRunning(handle));

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(caught == "child failure");
			CHECK(resumed);
			CHECK_FALSE(scene.IsCoroutineRunning(handle));
		}

		// uncaught rethrown from StartCoroutine
		CHECK_THROWS_AS(scene.StartCoroutine(MakeUncaughtParentCoroutine(false)), std::runtime_error);
		CHECK(scene.GetCoroutineScheduler().GetActiveCount() == 0);

		// uncaught rethrown from UpdateTimersAndCoroutines
		const CoroutineHandle uncaughtHandle = scene.StartCoroutine(MakeUncaughtParentCoroutine(true));
		CHECK(scene.IsCoroutineRunning(uncaughtHandle));
		CHECK_THROWS_AS(scene.UpdateTimersAndCoroutines(0.016f), std::runtime_error);
		CHECK_FALSE(scene.IsCoroutineRunning(uncaughtHandle));
		CHECK(scene.GetCoroutineScheduler().GetActiveCount() == 0);
	}

	TEST_CASE("StopCoroutine externally and from inside itself destroys frames cleanly")
	{
		Scene scene;

		// external stop
		{
			std::vector<std::string> events;
			int destroyed = 0;

			const CoroutineHandle handle = scene.StartCoroutine(MakeThreeLevelParentCoroutine(&events, &destroyed));
			CHECK(scene.IsCoroutineRunning(handle));
			CHECK(scene.StopCoroutine(handle));
			CHECK_FALSE(scene.StopCoroutine(handle));
			CHECK_FALSE(scene.StopCoroutine(CoroutineHandle{}));
			CHECK_FALSE(scene.IsCoroutineRunning(handle));
			CHECK(destroyed == 3);

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "root start", "mid start", "leaf start" });
		}

		// self-stop inside UpdateNormal
		{
			std::vector<std::string> events;
			int destroyed = 0;
			CoroutineHandle selfHandle;

			selfHandle = scene.StartCoroutine(MakeSelfStoppingCoroutine(&scene, &selfHandle, &events, &destroyed));
			CHECK(scene.IsCoroutineRunning(selfHandle));

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "start", "stopping self" });
			CHECK_FALSE(scene.IsCoroutineRunning(selfHandle));
			CHECK(destroyed == 1);
			CHECK(scene.GetCoroutineScheduler().GetActiveCount() == 0);

			scene.UpdateTimersAndCoroutines(0.016f);
			CHECK(events == std::vector<std::string>{ "start", "stopping self" });
		}
	}

	TEST_CASE("StopCoroutines(owner) and parent/child DestroyEntity auto-cancellation run destructors")
	{
		Scene scene;
		const Entity parent = scene.CreateEntity("Parent");
		const Entity child = scene.CreateEntity("Child");
		const Entity other = scene.CreateEntity("Other");
		scene.SetParent(child, parent);

		std::vector<std::string> parentEvents;
		std::vector<std::string> childEvents;
		std::vector<std::string> otherEvents;
		int parentDestroyed = 0;
		int childDestroyed = 0;
		int otherDestroyed = 0;

		const CoroutineHandle hParent = scene.StartCoroutine(parent, MakeOwnedLifetimeCoroutine(&parentEvents, &parentDestroyed));
		const CoroutineHandle hChild = scene.StartCoroutine(child, MakeOwnedLifetimeCoroutine(&childEvents, &childDestroyed));
		const CoroutineHandle hOther = scene.StartCoroutine(other, MakePrefixAndNextFrameCoroutine(&otherEvents));
		const CoroutineHandle hOtherOwned = scene.StartCoroutine(other, MakeLeafChildCoroutine(&otherEvents, &otherDestroyed));

		CHECK(scene.IsCoroutineRunning(hParent));
		CHECK(scene.IsCoroutineRunning(hChild));
		CHECK(scene.IsCoroutineRunning(hOther));
		CHECK(scene.IsCoroutineRunning(hOtherOwned));

		scene.StopCoroutines(other);
		CHECK_FALSE(scene.IsCoroutineRunning(hOther));
		CHECK_FALSE(scene.IsCoroutineRunning(hOtherOwned));
		CHECK(otherDestroyed == 1);

		scene.DestroyEntity(parent);
		CHECK_FALSE(scene.IsCoroutineRunning(hParent));
		CHECK_FALSE(scene.IsCoroutineRunning(hChild));
		CHECK(parentDestroyed == 3);
		CHECK(childDestroyed == 3);
		CHECK(scene.GetCoroutineScheduler().GetActiveCount() == 0);
	}

	TEST_CASE("Invalid coroutine arguments throw")
	{
		Scene scene;
		const Entity dead = scene.CreateEntity("Dead");
		scene.DestroyEntity(dead);
		const float nanValue = std::numeric_limits<float>::quiet_NaN();
		const float infValue = std::numeric_limits<float>::infinity();

		CHECK_THROWS_AS(scene.StartCoroutine(Coroutine{}), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(Entity{}, MakeImmediateCoroutine(nullptr)), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(dead, MakeImmediateCoroutine(nullptr)), ErrorHandler::Exception);

		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidSecondsCoroutine(nanValue)), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidSecondsCoroutine(infValue)), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidRealtimeSecondsCoroutine(nanValue)), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidRealtimeSecondsCoroutine(infValue)), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidWaitUntilCoroutine()), ErrorHandler::Exception);
		CHECK_THROWS_AS(scene.StartCoroutine(MakeInvalidWaitWhileCoroutine()), ErrorHandler::Exception);
	}

	TEST_CASE("HeadlessApplication::Step runs systems, timers, coroutines, and hooks in exact stage order")
	{
		TestApplication application;
		std::vector<std::string> events;
		bool keepFixedRunning = true;

		application.initializeScene = [&]()
			{
				application.scene.AddSystem(UpdateStage::Fixed, "Fixed", [&](Scene&, float) { events.push_back("fixed system"); });
				application.scene.AddSystem(UpdateStage::Normal, "Normal", [&](Scene&, float) { events.push_back("normal system"); });
				application.scene.AddSystem(UpdateStage::Late, "Late", [&](Scene&, float) { events.push_back("late system"); });

				application.scene.StartCoroutine(MakeFixedUpdateLoopCoroutine(&events, &keepFixedRunning));
				application.scene.SetTimeout(0.0f, [&]() { events.push_back("normal timer"); });
				application.scene.StartCoroutine(MakeSingleNormalFrameCoroutine(&events));
				application.scene.StartCoroutine(MakeEndOfFrameCoroutine(&events));
			};

		application.fixedUpdate = [&](float) { events.push_back("fixed hook"); };
		application.update = [&](float) { events.push_back("update"); };
		application.lateUpdate = [&](float) { events.push_back("late update"); };

		application.Initialize();
		CHECK(events.empty());

		// two fixed steps of 0.02s fit inside 0.05s
		application.Step(0.05f);

		const std::vector<std::string> expected = {
			"fixed system", "fixed coroutine", "fixed hook",
			"fixed system", "fixed coroutine", "fixed hook",
			"normal system", "normal timer", "normal coroutine", "update",
			"late system", "late update",
			"end of frame coroutine"
		};

		CHECK(events == expected);
		keepFixedRunning = false;
	}
}

TEST_SUITE("SceneResize")
{
	TEST_CASE("Scene::OnResize updates only cameras with matchViewportAspect enabled")
	{
		Scene scene;

		const Entity autoAspectCam = scene.CreateEntity("AutoCamera");
		CameraComponent& autoCamera = scene.GetRegistry().Add<CameraComponent>(autoAspectCam);
		autoCamera.settings.matchViewportAspect = true;
		autoCamera.settings.aspectRatio = 1.0f;

		const Entity fixedAspectCam = scene.CreateEntity("FixedCamera");
		CameraComponent& fixedCamera = scene.GetRegistry().Add<CameraComponent>(fixedAspectCam);
		fixedCamera.settings.matchViewportAspect = false;
		fixedCamera.settings.aspectRatio = 2.5f;

		scene.OnResize(1920, 1080);
		CHECK(autoCamera.settings.aspectRatio == doctest::Approx(1920.0f / 1080.0f));
		CHECK(fixedCamera.settings.aspectRatio == doctest::Approx(2.5f));

		// zero dimensions are ignored
		scene.OnResize(0, 720);
		scene.OnResize(1280, 0);
		CHECK(autoCamera.settings.aspectRatio == doctest::Approx(1920.0f / 1080.0f));
		CHECK(fixedCamera.settings.aspectRatio == doctest::Approx(2.5f));
	}
}
