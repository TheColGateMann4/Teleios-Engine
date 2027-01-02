#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Coroutine.h"

#include <optional>
#include <unordered_map>

struct CoroutineHandle
{
	std::uint64_t id = 0;

	constexpr bool IsNull() const noexcept
	{
		return id == 0;
	}

	bool operator==(const CoroutineHandle&) const = default;
};

class CoroutineScheduler
{
public:
	CoroutineScheduler() = default;
	CoroutineScheduler(const CoroutineScheduler&) = delete;
	CoroutineScheduler& operator=(const CoroutineScheduler&) = delete;
	~CoroutineScheduler() = default;

public:
	CoroutineHandle Start(Coroutine coroutine);
	CoroutineHandle Start(Entity owner, Coroutine coroutine);

	// nothing of it runs before the next UpdateNormal, which it then is part of like one which was waiting
	CoroutineHandle StartAtNextUpdate(Entity owner, Coroutine coroutine);

	bool Stop(CoroutineHandle handle);
	void StopAll(Entity owner);
	void StopAll();

	bool IsRunning(CoroutineHandle handle) const;
	size_t GetActiveCount() const;
	std::unordered_map<Entity, size_t> GetActiveCounts() const; // by owner, a null entity for those without one
	// the seconds which the innermost coroutine still waits, nothing if it doesn't wait for seconds
	std::optional<float> GetRemainingWait(CoroutineHandle handle) const;

	void UpdateFixed(float fixedDeltaTime);
	void UpdateNormal(float scaledDeltaTime, float unscaledDeltaTime);
	void UpdateEndOfFrame();

private:
	struct Entry
	{
		Entry() = default;
		Entry(const Entry&) = delete;
		Entry& operator=(const Entry&) = delete;

		CoroutineHandle handle;
		Entity owner;
		Coroutine root;
		bool cancelled = false;
		bool isExecuting = false;
		bool isStarting = false; // not run yet, see StartAtNextUpdate
	};

	struct LeafChain
	{
		Coroutine* pParent = nullptr;
		Coroutine* pLeaf = nullptr;
	};

private:
	static LeafChain GetActiveLeaf(Entry& entry) noexcept;
	static std::exception_ptr DriveEntry(Entry& entry);

	void UpdateWaitType(Coroutine::WaitType targetWaitType);
	void RemoveNonExecutingEntry(Entry* pTarget);
	void CleanupAfterUpdate();

private:
	std::vector<std::unique_ptr<Entry>> m_entries;
	std::vector<std::unique_ptr<Entry>> m_pending;
	std::uint64_t m_nextId = 1;
	bool m_isUpdating = false;
};
