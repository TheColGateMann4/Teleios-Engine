#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/CoroutineScheduler.h"
#include "Scene/TimerScheduler.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct CoroutineProgress;

enum class SceneActionKind : std::uint8_t
{
	Timeout,
	Interval,
	Coroutine
};

// what a scene file holds of one timer or coroutine of SceneActions
struct SavedSceneAction
{
	std::string action; // name in SceneActions
	SceneActionKind kind = SceneActionKind::Timeout;
	// until a timer fires, or the rest of the wait of a coroutine. Negative until it is set, so that one which can't
	// be read from a file is refused instead of firing at once
	float time = -1.0f;
	float interval = 0.0f;
	bool isRealtime = false;
	std::int32_t step = 0; // of the CoroutineProgress
	bool hasWait = false; // of a coroutine: whether 'time' is a rest
};

// the timers and coroutines of an entity which SceneActions started, so that they can be saved
struct SceneActionsComponent
{
	struct Entry
	{
		// name, kind, interval and realtime. Time and step are asked of the scheduler, and only stored in a kept one
		SavedSceneAction saved;
		TimerHandle timer;
		CoroutineHandle coroutine;
		std::shared_ptr<CoroutineProgress> progress; // which the coroutine holds too

		// of a file whose action isn't registered: does nothing, and is saved as it is
		bool IsKept() const noexcept
		{
			return timer.IsNull() && coroutine.IsNull();
		}
	};

	SceneActionsComponent() = default;
	SceneActionsComponent(const SceneActionsComponent&) = delete;
	SceneActionsComponent& operator=(const SceneActionsComponent&) = delete;
	SceneActionsComponent(SceneActionsComponent&&) noexcept = default;
	SceneActionsComponent& operator=(SceneActionsComponent&&) noexcept = default;

	std::vector<Entry> entries; // those of one scheduler in the order in which they were started
	size_t cleanSize = 8; // entries which are over are removed once there are this many
};
