#include "TimerScheduler.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

TimerHandle TimerScheduler::SetTimeout(float delay, std::move_only_function<void()> callback, bool isRealtime)
{
	return SetTimeout(Entity{}, delay, std::move(callback), isRealtime);
}

TimerHandle TimerScheduler::SetTimeout(Entity owner, float delay, std::move_only_function<void()> callback, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Timer callback cannot be empty", !callback);
	THROW_INTERNAL_ERROR_IF("Timer delay must be finite and non-negative", delay < 0.0f || !std::isfinite(delay));

	return AddTimer(owner, delay, 0.0f, false, isRealtime, std::move(callback));
}

TimerHandle TimerScheduler::SetInterval(float interval, std::move_only_function<void()> callback, bool isRealtime)
{
	return SetInterval(Entity{}, interval, std::move(callback), isRealtime);
}

TimerHandle TimerScheduler::SetInterval(Entity owner, float interval, std::move_only_function<void()> callback, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Timer callback cannot be empty", !callback);
	THROW_INTERNAL_ERROR_IF("Timer interval must be finite and positive", !(interval > 0.0f) || !std::isfinite(interval));

	return AddTimer(owner, interval, interval, true, isRealtime, std::move(callback));
}

TimerHandle TimerScheduler::ResumeInterval(Entity owner, float remaining, float interval, std::move_only_function<void()> callback, bool isRealtime)
{
	THROW_INTERNAL_ERROR_IF("Timer callback cannot be empty", !callback);
	THROW_INTERNAL_ERROR_IF("Timer delay must be finite and non-negative", remaining < 0.0f || !std::isfinite(remaining));
	THROW_INTERNAL_ERROR_IF("Timer interval must be finite and positive", !(interval > 0.0f) || !std::isfinite(interval));

	return AddTimer(owner, remaining, interval, true, isRealtime, std::move(callback));
}

bool TimerScheduler::Cancel(TimerHandle handle)
{
	if (handle.IsNull())
		return false;

	auto cancelIn = [this, handle](std::vector<Entry>& entries) -> bool
	{
		for (size_t i = 0; i < entries.size(); i++)
		{
			Entry& entry = entries[i];
			if (entry.handle != handle)
				continue;

			if (entry.cancelled)
				return false;

			entry.cancelled = true;
			if (!m_isUpdating)
			{
				Entry removed = std::move(entries[i]);
				entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
			}

			return true;
		}

		return false;
	};

	if (cancelIn(m_timers))
		return true;

	return cancelIn(m_pendingTimers);
}

void TimerScheduler::CancelAll(Entity owner)
{
	if (owner.IsNull())
		return;

	auto cancelOwned = [owner](std::vector<Entry>& entries)
	{
		for (Entry& entry : entries)
		{
			if (entry.owner == owner)
				entry.cancelled = true;
		}
	};

	cancelOwned(m_timers);
	cancelOwned(m_pendingTimers);

	if (!m_isUpdating)
	{
		std::erase_if(m_timers, [](const Entry& entry)
		{
			return entry.cancelled;
		});
		std::erase_if(m_pendingTimers, [](const Entry& entry)
		{
			return entry.cancelled;
		});
	}
}

void TimerScheduler::CancelAll()
{
	if (m_isUpdating)
	{
		for (Entry& entry : m_timers)
			entry.cancelled = true;

		for (Entry& entry : m_pendingTimers)
			entry.cancelled = true;

		return;
	}

	m_timers.clear();
	m_pendingTimers.clear();
}

bool TimerScheduler::IsActive(TimerHandle handle) const
{
	return Find(handle) != nullptr;
}

size_t TimerScheduler::GetActiveCount() const
{
	size_t count = 0;

	for (const Entry& entry : m_timers)
	{
		if (!entry.cancelled)
			count++;
	}

	for (const Entry& entry : m_pendingTimers)
	{
		if (!entry.cancelled)
			count++;
	}

	return count;
}

std::unordered_map<Entity, size_t> TimerScheduler::GetActiveCounts() const
{
	std::unordered_map<Entity, size_t> counts;

	for (const std::vector<Entry>* pEntries : { &m_timers, &m_pendingTimers })
		for (const Entry& entry : *pEntries)
		{
			if (!entry.cancelled)
				counts[entry.owner]++;
		}

	return counts;
}

std::optional<float> TimerScheduler::GetRemaining(TimerHandle handle) const
{
	const Entry* pEntry = Find(handle);

	return pEntry != nullptr ? std::optional<float>(pEntry->remaining) : std::nullopt;
}

void TimerScheduler::Update(float scaledDeltaTime, float unscaledDeltaTime)
{
	THROW_OBJECT_STATE_ERROR_IF("TimerScheduler::Update cannot be called while already updating", m_isUpdating);

	struct UpdateScopeGuard
	{
		explicit UpdateScopeGuard(TimerScheduler& target)
			:
			scheduler(target)
		{
		}

		~UpdateScopeGuard()
		{
			scheduler.CleanupAfterUpdate();
		}

		TimerScheduler& scheduler;
	};

	m_isUpdating = true;
	UpdateScopeGuard guard{ *this };

	for (size_t i = 0; i < m_timers.size(); i++)
	{
		Entry& entry = m_timers[i];
		if (entry.cancelled)
			continue;

		const float dt = entry.isRealtime ? unscaledDeltaTime : scaledDeltaTime;
		entry.remaining -= dt;

		if (!entry.isInterval)
		{
			if (entry.remaining <= 0.0f)
			{
				entry.cancelled = true;
				entry.callback();
			}

			continue;
		}

		// re-check cancelled each iteration in case callback cancels the interval
		while (!entry.cancelled && entry.remaining <= 0.0f)
		{
			entry.remaining += entry.interval;
			entry.callback();
		}
	}
}

const TimerScheduler::Entry* TimerScheduler::Find(TimerHandle handle) const
{
	if (handle.IsNull())
		return nullptr;

	// ids only grow: both lists are in the order in which timers were added, and erasing keeps it
	for (const std::vector<Entry>* pEntries : { &m_timers, &m_pendingTimers })
	{
		const auto found = std::ranges::lower_bound(*pEntries, handle.id, {}, [](const Entry& entry) { return entry.handle.id; });

		if (found != pEntries->end() && found->handle == handle)
			return found->cancelled ? nullptr : &*found;
	}

	return nullptr;
}

TimerHandle TimerScheduler::AddTimer(Entity owner, float remaining, float interval, bool isInterval, bool isRealtime, std::move_only_function<void()> callback)
{
	Entry entry;
	entry.handle = TimerHandle{ m_nextId++ };
	entry.owner = owner;
	entry.callback = std::move(callback);
	entry.remaining = remaining;
	entry.interval = interval;
	entry.isInterval = isInterval;
	entry.isRealtime = isRealtime;

	TimerHandle handle = entry.handle;
	if (m_isUpdating)
		m_pendingTimers.push_back(std::move(entry));
	else
		m_timers.push_back(std::move(entry));

	return handle;
}

void TimerScheduler::CleanupAfterUpdate()
{
	// move cancelled entries out first so callback captures destructed on cleanup see a consistent scheduler
	std::vector<Entry> toDestroy;
	for (Entry& entry : m_timers)
	{
		if (entry.cancelled)
			toDestroy.push_back(std::move(entry));
	}

	std::erase_if(m_timers, [](const Entry& entry)
	{
		return entry.cancelled;
	});

	for (Entry& pending : m_pendingTimers)
	{
		if (!pending.cancelled)
			m_timers.push_back(std::move(pending));
		else
			toDestroy.push_back(std::move(pending));
	}

	m_pendingTimers.clear();
	m_isUpdating = false;
}
