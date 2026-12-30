#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"

struct TimerHandle
{
	std::uint64_t id = 0;

	constexpr bool IsNull() const noexcept
	{
		return id == 0;
	}

	bool operator==(const TimerHandle&) const = default;
};

class TimerScheduler
{
public:
	TimerScheduler() = default;
	TimerScheduler(const TimerScheduler&) = delete;
	TimerScheduler& operator=(const TimerScheduler&) = delete;

public:
	TimerHandle SetTimeout(float delay, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetTimeout(Entity owner, float delay, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetInterval(float interval, std::move_only_function<void()> callback, bool isRealtime = false);
	TimerHandle SetInterval(Entity owner, float interval, std::move_only_function<void()> callback, bool isRealtime = false);

	bool Cancel(TimerHandle handle);
	void CancelAll(Entity owner);
	void CancelAll();

	bool IsActive(TimerHandle handle) const;
	size_t GetActiveCount() const;

	void Update(float scaledDeltaTime, float unscaledDeltaTime);

private:
	struct Entry
	{
		Entry() = default;
		Entry(const Entry&) = delete;
		Entry& operator=(const Entry&) = delete;
		Entry(Entry&&) noexcept = default;
		Entry& operator=(Entry&&) noexcept = default;

		TimerHandle handle;
		Entity owner;
		std::move_only_function<void()> callback;
		float remaining = 0.0f;
		float interval = 0.0f;
		bool isInterval = false;
		bool isRealtime = false;
		bool cancelled = false;
	};

private:
	TimerHandle AddTimer(Entity owner, float remaining, float interval, bool isInterval, bool isRealtime, std::move_only_function<void()> callback);
	void CleanupAfterUpdate();

private:
	std::vector<Entry> m_timers;
	std::vector<Entry> m_pendingTimers;
	std::uint64_t m_nextId = 1;
	bool m_isUpdating = false;
};
