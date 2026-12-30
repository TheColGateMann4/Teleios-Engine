#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"
#include "Scene/Coroutine.h"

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

	bool Stop(CoroutineHandle handle);
	void StopAll(Entity owner);
	void StopAll();

	bool IsRunning(CoroutineHandle handle) const;
	size_t GetActiveCount() const;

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
