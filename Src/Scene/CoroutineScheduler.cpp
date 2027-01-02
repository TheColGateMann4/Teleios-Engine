#include "CoroutineScheduler.h"
#include "Macros/ErrorMacros.h"

CoroutineHandle CoroutineScheduler::Start(Coroutine coroutine)
{
	return Start(Entity{}, std::move(coroutine));
}

CoroutineHandle CoroutineScheduler::Start(Entity owner, Coroutine coroutine)
{
	THROW_INTERNAL_ERROR_IF("Cannot start an invalid coroutine", !coroutine.IsValid());

	std::unique_ptr<Entry> pEntry = std::make_unique<Entry>();
	pEntry->handle = CoroutineHandle{ m_nextId++ };
	pEntry->owner = owner;
	pEntry->root = std::move(coroutine);

	CoroutineHandle handle = pEntry->handle;
	Entry* pRawEntry = pEntry.get();

	// insert before running so synchronous code can query IsRunning/Stop, and unique_ptr keeps pRawEntry stable
	if (m_isUpdating)
		m_pending.push_back(std::move(pEntry));
	else
		m_entries.push_back(std::move(pEntry));

	pRawEntry->isExecuting = true;
	std::exception_ptr ex = DriveEntry(*pRawEntry);
	pRawEntry->isExecuting = false;

	if (ex)
	{
		pRawEntry->cancelled = true;
		RemoveNonExecutingEntry(pRawEntry);
		std::rethrow_exception(ex);
	}

	if (pRawEntry->cancelled)
		RemoveNonExecutingEntry(pRawEntry);

	return handle;
}

CoroutineHandle CoroutineScheduler::StartAtNextUpdate(Entity owner, Coroutine coroutine)
{
	THROW_INTERNAL_ERROR_IF("Cannot start an invalid coroutine", !coroutine.IsValid());

	std::unique_ptr<Entry> pEntry = std::make_unique<Entry>();
	pEntry->handle = CoroutineHandle{ m_nextId++ };
	pEntry->owner = owner;
	pEntry->root = std::move(coroutine);
	pEntry->isStarting = true;

	const CoroutineHandle handle = pEntry->handle;

	if (m_isUpdating)
		m_pending.push_back(std::move(pEntry));
	else
		m_entries.push_back(std::move(pEntry));

	return handle;
}

bool CoroutineScheduler::Stop(CoroutineHandle handle)
{
	if (handle.IsNull())
		return false;

	auto stopIn = [this, handle](std::vector<std::unique_ptr<Entry>>& entries) -> bool
	{
		for (size_t i = 0; i < entries.size(); i++)
		{
			Entry& entry = *entries[i];
			if (entry.handle != handle)
				continue;

			if (entry.cancelled)
				return false;

			entry.cancelled = true;

			// never destroy a coroutine frame while it is on the call stack
			if (!entry.isExecuting)
			{
				Coroutine destroyedRoot = std::move(entry.root);
				if (!m_isUpdating)
				{
					std::unique_ptr<Entry> removed = std::move(entries[i]);
					entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
				}
			}

			return true;
		}

		return false;
	};

	if (stopIn(m_entries))
		return true;

	return stopIn(m_pending);
}

void CoroutineScheduler::StopAll(Entity owner)
{
	if (owner.IsNull())
		return;

	std::vector<Coroutine> toDestroy;

	auto markIn = [owner, &toDestroy](std::vector<std::unique_ptr<Entry>>& entries)
	{
		for (std::unique_ptr<Entry>& pEntry : entries)
		{
			if (pEntry->cancelled || pEntry->owner != owner)
				continue;

			pEntry->cancelled = true;
			if (!pEntry->isExecuting)
				toDestroy.push_back(std::move(pEntry->root));
		}
	};

	markIn(m_entries);
	markIn(m_pending);

	if (!m_isUpdating)
	{
		std::erase_if(m_entries, [](const std::unique_ptr<Entry>& pEntry)
		{
			return pEntry->cancelled && !pEntry->isExecuting;
		});
		std::erase_if(m_pending, [](const std::unique_ptr<Entry>& pEntry)
		{
			return pEntry->cancelled && !pEntry->isExecuting;
		});
	}
}

void CoroutineScheduler::StopAll()
{
	std::vector<Coroutine> toDestroy;

	auto markIn = [&toDestroy](std::vector<std::unique_ptr<Entry>>& entries)
	{
		for (std::unique_ptr<Entry>& pEntry : entries)
		{
			if (pEntry->cancelled)
				continue;

			pEntry->cancelled = true;
			if (!pEntry->isExecuting)
				toDestroy.push_back(std::move(pEntry->root));
		}
	};

	markIn(m_entries);
	markIn(m_pending);

	if (!m_isUpdating)
	{
		std::erase_if(m_entries, [](const std::unique_ptr<Entry>& pEntry)
		{
			return pEntry->cancelled && !pEntry->isExecuting;
		});
		std::erase_if(m_pending, [](const std::unique_ptr<Entry>& pEntry)
		{
			return pEntry->cancelled && !pEntry->isExecuting;
		});
	}
}

bool CoroutineScheduler::IsRunning(CoroutineHandle handle) const
{
	if (handle.IsNull())
		return false;

	for (const std::unique_ptr<Entry>& pEntry : m_entries)
	{
		if (pEntry->handle == handle)
			return !pEntry->cancelled;
	}

	for (const std::unique_ptr<Entry>& pEntry : m_pending)
	{
		if (pEntry->handle == handle)
			return !pEntry->cancelled;
	}

	return false;
}

size_t CoroutineScheduler::GetActiveCount() const
{
	size_t count = 0;

	for (const std::unique_ptr<Entry>& pEntry : m_entries)
	{
		if (!pEntry->cancelled)
			count++;
	}

	for (const std::unique_ptr<Entry>& pEntry : m_pending)
	{
		if (!pEntry->cancelled)
			count++;
	}

	return count;
}

std::unordered_map<Entity, size_t> CoroutineScheduler::GetActiveCounts() const
{
	std::unordered_map<Entity, size_t> counts;

	for (const std::vector<std::unique_ptr<Entry>>* pEntries : { &m_entries, &m_pending })
		for (const std::unique_ptr<Entry>& pEntry : *pEntries)
		{
			if (!pEntry->cancelled)
				counts[pEntry->owner]++;
		}

	return counts;
}

std::optional<float> CoroutineScheduler::GetRemainingWait(CoroutineHandle handle) const
{
	if (handle.IsNull())
		return std::nullopt;

	for (const std::vector<std::unique_ptr<Entry>>* pEntries : { &m_entries, &m_pending })
		for (const std::unique_ptr<Entry>& pEntry : *pEntries)
		{
			if (pEntry->handle != handle || pEntry->cancelled)
				continue;

			const LeafChain chain = GetActiveLeaf(*pEntry);
			if (chain.pLeaf == nullptr || !chain.pLeaf->IsValid())
				return std::nullopt;

			const Coroutine::promise_type& promise = chain.pLeaf->GetHandle().promise();
			if (promise.waitType != Coroutine::WaitType::Seconds && promise.waitType != Coroutine::WaitType::SecondsRealtime)
				return std::nullopt;

			return promise.remaining;
		}

	return std::nullopt;
}

void CoroutineScheduler::UpdateFixed(float)
{
	UpdateWaitType(Coroutine::WaitType::FixedUpdate);
}

void CoroutineScheduler::UpdateNormal(float scaledDeltaTime, float unscaledDeltaTime)
{
	THROW_OBJECT_STATE_ERROR_IF("CoroutineScheduler::UpdateNormal cannot be called while already updating", m_isUpdating);

	struct UpdateScopeGuard
	{
		explicit UpdateScopeGuard(CoroutineScheduler& target)
			:
			scheduler(target)
		{
		}

		~UpdateScopeGuard()
		{
			scheduler.CleanupAfterUpdate();
		}

		CoroutineScheduler& scheduler;
	};

	struct ExecutionGuard
	{
		explicit ExecutionGuard(Entry& target)
			:
			entry(target)
		{
		}

		~ExecutionGuard()
		{
			entry.isExecuting = false;
			if (!completedNormally)
				entry.cancelled = true;
		}

		Entry& entry;
		bool completedNormally = false;
	};

	m_isUpdating = true;
	UpdateScopeGuard updateGuard{ *this };

	for (size_t i = 0; i < m_entries.size(); i++)
	{
		Entry* pEntry = m_entries[i].get();
		if (pEntry->cancelled)
			continue;

		const bool isStarting = std::exchange(pEntry->isStarting, false);
		if (isStarting)
		{
			pEntry->isExecuting = true;
			std::exception_ptr ex = DriveEntry(*pEntry);
			pEntry->isExecuting = false;

			if (ex)
			{
				pEntry->cancelled = true;
				std::rethrow_exception(ex);
			}

			if (pEntry->cancelled)
				continue;
		}

		LeafChain chain = GetActiveLeaf(*pEntry);
		if (chain.pLeaf == nullptr || !chain.pLeaf->IsValid())
			continue;

		auto& leafPromise = chain.pLeaf->GetHandle().promise();
		bool shouldResume = false;

		switch (leafPromise.waitType)
		{
			case Coroutine::WaitType::NextFrame:
				shouldResume = !isStarting; // the frame in which it started doesn't count
				break;

			case Coroutine::WaitType::Seconds:
				leafPromise.remaining -= scaledDeltaTime;
				shouldResume = leafPromise.remaining <= 0.0f;
				break;

			case Coroutine::WaitType::SecondsRealtime:
				leafPromise.remaining -= unscaledDeltaTime;
				shouldResume = leafPromise.remaining <= 0.0f;
				break;

			case Coroutine::WaitType::Until:
			{
				pEntry->isExecuting = true;
				ExecutionGuard execGuard{ *pEntry };
				shouldResume = leafPromise.predicate && leafPromise.predicate();
				execGuard.completedNormally = true;
				break;
			}

			case Coroutine::WaitType::While:
			{
				pEntry->isExecuting = true;
				ExecutionGuard execGuard{ *pEntry };
				shouldResume = !(leafPromise.predicate && leafPromise.predicate());
				execGuard.completedNormally = true;
				break;
			}

			case Coroutine::WaitType::FixedUpdate:
			case Coroutine::WaitType::EndOfFrame:
			case Coroutine::WaitType::None:
			case Coroutine::WaitType::Child:
				break;
		}

		if (pEntry->cancelled || !shouldResume)
			continue;

		pEntry->isExecuting = true;
		std::exception_ptr ex = DriveEntry(*pEntry);
		pEntry->isExecuting = false;

		if (ex)
		{
			pEntry->cancelled = true;
			std::rethrow_exception(ex);
		}
	}
}

void CoroutineScheduler::UpdateEndOfFrame()
{
	UpdateWaitType(Coroutine::WaitType::EndOfFrame);
}

CoroutineScheduler::LeafChain CoroutineScheduler::GetActiveLeaf(Entry& entry) noexcept
{
	Coroutine* pParent = nullptr;
	Coroutine* pCurrent = &entry.root;

	while (pCurrent != nullptr && pCurrent->IsValid())
	{
		auto& promise = pCurrent->GetHandle().promise();
		if (promise.waitType == Coroutine::WaitType::Child && promise.child && promise.child->IsValid())
		{
			pParent = pCurrent;
			pCurrent = promise.child.get();
		}
		else
		{
			break;
		}
	}

	return { pParent, pCurrent };
}

std::exception_ptr CoroutineScheduler::DriveEntry(Entry& entry)
{
	while (!entry.cancelled)
	{
		LeafChain chain = GetActiveLeaf(entry);
		if (chain.pLeaf == nullptr || !chain.pLeaf->IsValid())
			break;

		Coroutine* pLeaf = chain.pLeaf;
		Coroutine* pParent = chain.pParent;
		std::coroutine_handle<Coroutine::promise_type> leafHandle = pLeaf->GetHandle();
		Coroutine::promise_type& leafPromise = leafHandle.promise();

		leafPromise.waitType = Coroutine::WaitType::None;
		leafPromise.remaining = 0.0f;
		leafPromise.predicate = {};

		leafHandle.resume();

		if (entry.cancelled)
			break;

		if (pLeaf->IsDone())
		{
			if (leafPromise.exception)
			{
				std::exception_ptr ex = std::exchange(leafPromise.exception, nullptr);
				if (pParent != nullptr)
				{
					Coroutine::promise_type& parentPromise = pParent->GetHandle().promise();
					parentPromise.childException = std::move(ex);
					parentPromise.child.reset();
					parentPromise.waitType = Coroutine::WaitType::None;
					continue;
				}

				return ex;
			}

			if (pParent != nullptr)
			{
				Coroutine::promise_type& parentPromise = pParent->GetHandle().promise();
				parentPromise.child.reset();
				parentPromise.waitType = Coroutine::WaitType::None;
				continue;
			}

			entry.cancelled = true;
			return nullptr;
		}

		if (leafPromise.waitType == Coroutine::WaitType::Child)
			continue;

		break;
	}

	return nullptr;
}

void CoroutineScheduler::UpdateWaitType(Coroutine::WaitType targetWaitType)
{
	THROW_OBJECT_STATE_ERROR_IF("CoroutineScheduler cannot be updated while already updating", m_isUpdating);

	struct UpdateScopeGuard
	{
		explicit UpdateScopeGuard(CoroutineScheduler& target)
			:
			scheduler(target)
		{
		}

		~UpdateScopeGuard()
		{
			scheduler.CleanupAfterUpdate();
		}

		CoroutineScheduler& scheduler;
	};

	m_isUpdating = true;
	UpdateScopeGuard updateGuard{ *this };

	for (size_t i = 0; i < m_entries.size(); i++)
	{
		Entry* pEntry = m_entries[i].get();
		if (pEntry->cancelled)
			continue;

		LeafChain chain = GetActiveLeaf(*pEntry);
		if (chain.pLeaf == nullptr || !chain.pLeaf->IsValid())
			continue;

		if (chain.pLeaf->GetHandle().promise().waitType != targetWaitType)
			continue;

		pEntry->isExecuting = true;
		std::exception_ptr ex = DriveEntry(*pEntry);
		pEntry->isExecuting = false;

		if (ex)
		{
			pEntry->cancelled = true;
			std::rethrow_exception(ex);
		}
	}
}

void CoroutineScheduler::RemoveNonExecutingEntry(Entry* pTarget)
{
	// if updating, m_entries must not be compacted; only m_pending can drop finished/faulted entries safely
	auto removeFrom = [pTarget](std::vector<std::unique_ptr<Entry>>& entries) -> bool
	{
		for (size_t i = 0; i < entries.size(); i++)
		{
			if (entries[i].get() == pTarget)
			{
				std::unique_ptr<Entry> removed = std::move(entries[i]);
				entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
				return true;
			}
		}

		return false;
	};

	if (m_isUpdating)
	{
		removeFrom(m_pending);
		return;
	}

	if (!removeFrom(m_entries))
		removeFrom(m_pending);
}

void CoroutineScheduler::CleanupAfterUpdate()
{
	std::vector<std::unique_ptr<Entry>> toDestroy;

	for (std::unique_ptr<Entry>& pEntry : m_entries)
	{
		if (pEntry->cancelled)
			toDestroy.push_back(std::move(pEntry));
	}

	std::erase_if(m_entries, [](const std::unique_ptr<Entry>& pEntry)
	{
		return pEntry == nullptr;
	});

	for (std::unique_ptr<Entry>& pPending : m_pending)
	{
		if (!pPending->cancelled)
			m_entries.push_back(std::move(pPending));
		else
			toDestroy.push_back(std::move(pPending));
	}

	m_pending.clear();
	m_isUpdating = false;
}
