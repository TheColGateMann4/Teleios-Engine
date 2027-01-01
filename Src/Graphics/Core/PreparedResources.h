#pragma once
#include "Includes/CppIncludes.h"
#include "System/JobSystem.h"

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

namespace PreparedDetail
{
	// one resource which a job prepares. The handles own it, dropping the last one cancels the job
	struct Entry
	{
		Entry() = default;
		Entry(const Entry&) = delete;

		virtual ~Entry()
		{
			job.Cancel();
		}

		Job<void> job;
		std::atomic<bool> hasFailed = false;
	};

	template<class R>
	struct TypedEntry : Entry
	{
		std::optional<R> result; // written by the job, read after it is done
	};
}

// keeps prepared resources alive until they are taken or the handle is dropped
class PreparedHandle
{
	friend class PreparedResources;

public:
	PreparedHandle() = default;

public:
	// also true for failed and cancelled ones, and for a handle without resources
	bool IsDone() const;

	// something could not be prepared. Creating the resource then tries again and throws the reason
	bool HasFailed() const;

	// jobs which have not started run on the calling thread
	void Wait() const;

	// takes over the resources of the other handle
	void Add(PreparedHandle&& other);

private:
	std::vector<std::shared_ptr<PreparedDetail::Entry>> m_entries;
};

// resources which jobs prepare for the constructors of the main thread, found like in ResourceList. Every thread may use it
class PreparedResources
{
public:
	// runs work in a job, unless the resource is already being prepared. R is what the constructor takes
	template<class T, class R, class F>
	PreparedHandle Prepare(const std::string& identifier, JobSystem& jobs, JobPriority priority, F&& work)
	{
		const std::lock_guard lock(m_mutex);

		std::weak_ptr<PreparedDetail::Entry>& slot = m_entries[{ typeid(T), identifier }];
		std::shared_ptr<PreparedDetail::Entry> entry = slot.lock();

		if (!entry)
		{
			auto typedEntry = std::make_shared<PreparedDetail::TypedEntry<R>>();

			// weak, so that a dropped handle frees the result
			typedEntry->job = jobs.Run([weakEntry = std::weak_ptr(typedEntry), work = std::forward<F>(work)]() mutable
				{
					const auto running = weakEntry.lock();

					if (!running)
						return;

					try
					{
						running->result.emplace(work());
					}
					catch (...)
					{
						// the constructor does the work itself and throws there
						running->hasFailed = true;
					}
				}, priority);

			entry = std::move(typedEntry);
			slot = entry;
		}

		PreparedHandle handle;
		handle.m_entries.push_back(std::move(entry));

		return handle;
	}

	// the prepared result, once. Waits for the job, or runs it here if it has not started.
	// Nothing if it was not prepared or failed
	template<class T, class R>
	std::optional<R> Take(const std::string& identifier)
	{
		std::shared_ptr<PreparedDetail::Entry> entry;

		{
			const std::lock_guard lock(m_mutex);

			const auto found = m_entries.find({ typeid(T), identifier });

			if (found == m_entries.end())
				return {};

			entry = found->second.lock();
			m_entries.erase(found);
		}

		if (!entry)
			return {};

		entry->job.Wait();

		return std::exchange(static_cast<PreparedDetail::TypedEntry<R>&>(*entry).result, std::nullopt);
	}

private:
	std::mutex m_mutex;
	std::map<std::pair<std::type_index, std::string>, std::weak_ptr<PreparedDetail::Entry>> m_entries;
};
