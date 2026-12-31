#include "JobSystem.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>

namespace JobDetail
{
	struct Core
	{
		std::mutex mutex;
		std::condition_variable workAvailable;
		std::condition_variable jobEnded;

		// entries which are not queued anymore, since they were cancelled or run by a waiting thread, are skipped
		std::deque<std::shared_ptr<State>> normalJobs;
		std::deque<std::shared_ptr<State>> backgroundJobs;

		std::deque<std::move_only_function<void()>> mainFunctions;
		unsigned long long addedMainFunctions = 0;
		unsigned long long takenMainFunctions = 0;

		unsigned int runningJobs = 0;
		unsigned int busyBackgroundWorkers = 0;
		unsigned int backgroundLimit = 1;
		bool isStopping = false;
	};
}

namespace
{
	using JobDetail::Core;
	using JobDetail::State;
	using JobDetail::Status;

	thread_local const Core* t_workerOf = nullptr;
	thread_local bool t_isBackgroundWorker = false;
	thread_local JobPriority t_priority = JobPriority::Normal;

	bool IsEnded(Status status)
	{
		return status == Status::Finished || status == Status::Failed || status == Status::Cancelled;
	}

	// the job has to be queued and the lock held
	void Execute(const std::shared_ptr<State>& state, std::unique_lock<std::mutex>& lock)
	{
		Core& core = *state->core;

		state->status = Status::Running;
		core.runningJobs++;

		// a worker which waits runs the awaited job even above the limit, otherwise it could wait forever
		const bool becomesBackgroundWorker = state->priority == JobPriority::Background && t_workerOf == &core && !t_isBackgroundWorker;

		if (becomesBackgroundWorker)
		{
			t_isBackgroundWorker = true;
			core.busyBackgroundWorkers++;
		}

		lock.unlock();

		std::exception_ptr exception;
		const JobPriority previousPriority = t_priority;
		t_priority = state->priority;

		try
		{
			state->Invoke();
		}
		catch (...)
		{
			exception = std::current_exception();
		}

		// captures are released before anyone sees the job as done
		state->ReleaseFunction();
		t_priority = previousPriority;

		std::move_only_function<void(const std::shared_ptr<State>&)> completion = std::move(state->completion);
		state->completion = nullptr;

		lock.lock();

		state->exception = exception;
		state->status = exception ? Status::Failed : Status::Finished;

		if (completion && !core.isStopping)
		{
			core.mainFunctions.push_back([completion = std::move(completion), state]() mutable { completion(state); });
			core.addedMainFunctions++;
			completion = nullptr;
		}

		core.runningJobs--;

		if (becomesBackgroundWorker)
		{
			t_isBackgroundWorker = false;
			core.busyBackgroundWorkers--;
			core.workAvailable.notify_one();
		}

		core.jobEnded.notify_all();

		// a dropped completion may own things which use the system
		if (completion)
		{
			lock.unlock();
			completion = nullptr;
			lock.lock();
		}
	}

	// the job has to be in Cancelling state, and the lock must not be held
	void FinishCancel(State& state)
	{
		state.ReleaseFunction();
		state.completion = nullptr;

		{
			const std::lock_guard lock(state.core->mutex);
			state.status = Status::Cancelled;
		}

		state.core->jobEnded.notify_all();
	}

	void RunWorker(const std::shared_ptr<Core>& core, unsigned int index)
	{
		SetThreadDescription(GetCurrentThread(), (L"Job worker " + std::to_wstring(index)).c_str());
		t_workerOf = core.get();

		std::unique_lock lock(core->mutex);

		const auto canTakeBackground = [&core]()
			{
				return !core->backgroundJobs.empty() && core->busyBackgroundWorkers < core->backgroundLimit;
			};

		while (true)
		{
			core->workAvailable.wait(lock, [&]() { return core->isStopping || !core->normalJobs.empty() || canTakeBackground(); });

			if (core->isStopping)
				return;

			auto& queue = !core->normalJobs.empty() ? core->normalJobs : core->backgroundJobs;

			std::shared_ptr<State> state = std::move(queue.front());
			queue.pop_front();

			if (state->status == Status::Queued)
				Execute(state, lock);

			// the last owner destroys the result, which must not happen under the lock
			lock.unlock();
			state.reset();
			lock.lock();
		}
	}

	std::string DescribeException(const std::exception_ptr& exception)
	{
		try
		{
			std::rethrow_exception(exception);
		}
		catch (const ErrorHandler::Exception& error)
		{
			return error.what();
		}
		catch (const std::exception& error)
		{
			return error.what();
		}
		catch (...)
		{
			return "unknown exception";
		}
	}
}

namespace JobDetail
{
	State::~State()
	{
		if (status != Status::Failed || isObserved)
			return;

		try
		{
			std::string message = "Job failed and nobody looked: " + DescribeException(exception);
			std::replace(message.begin(), message.end(), '\n', ' ');
			message += '\n';

			OutputDebugStringA(message.c_str());
		}
		catch (...)
		{
			OutputDebugStringA("Job failed and nobody looked\n");
		}
	}

	bool State::IsDone() const
	{
		return IsEnded(status);
	}

	bool State::HasFailed()
	{
		if (status != Status::Failed)
			return false;

		isObserved = true;
		return true;
	}

	bool State::IsCancelled() const
	{
		return status == Status::Cancelled;
	}

	bool State::Cancel()
	{
		{
			const std::lock_guard lock(core->mutex);

			if (status != Status::Queued)
				return false;

			status = Status::Cancelling;
		}

		FinishCancel(*this);
		return true;
	}

	void State::Wait()
	{
		if (IsDone())
			return;

		std::unique_lock lock(core->mutex);

		// only the awaited job is run here, so a short wait can't turn into a long one
		if (status == Status::Queued)
			Execute(shared_from_this(), lock);
		else
			core->jobEnded.wait(lock, [this]() { return IsDone(); });
	}

	void State::CheckResult()
	{
		Wait();

		THROW_OBJECT_STATE_ERROR_IF("Job was cancelled, it has no result", IsCancelled());

		if (HasFailed())
			std::rethrow_exception(exception);
	}

	void CheckHandle(const State* state)
	{
		THROW_OBJECT_STATE_ERROR_IF("Job handle is empty", state == nullptr);
	}
}

JobSystem::JobSystem(unsigned int workerCount)
	:
	m_core(std::make_shared<JobDetail::Core>()),
	m_mainThread(std::this_thread::get_id()),
	m_workerCount(workerCount)
{
	if (m_workerCount == 0)
	{
		const unsigned int processorCount = std::thread::hardware_concurrency();
		m_workerCount = processorCount > 2 ? processorCount - 2 : 1;
	}

	m_core->backgroundLimit = m_workerCount > 1 ? m_workerCount - 1 : 1;
	m_workers.reserve(m_workerCount);

	try
	{
		for (unsigned int i = 0; i < m_workerCount; i++)
			m_workers.emplace_back(RunWorker, m_core, i);
	}
	catch (...)
	{
		Stop();
		throw;
	}
}

JobSystem::~JobSystem()
{
	Stop();
}

unsigned int JobSystem::GetWorkerCount() const
{
	return m_workerCount;
}

void JobSystem::ParallelFor(size_t count, size_t grain, const std::function<void(size_t begin, size_t end)>& function)
{
	THROW_INTERNAL_ERROR_IF("Grain of ParallelFor has to be positive", grain == 0);

	if (count == 0)
		return;

	struct Loop
	{
		std::mutex mutex;
		std::condition_variable rangeEnded;
		const std::function<void(size_t, size_t)>* pFunction = nullptr; // only valid while a range is running
		size_t count = 0;
		size_t grain = 0;
		size_t rangeCount = 0;
		size_t nextRange = 0;
		size_t runningRanges = 0;
		std::exception_ptr exception;
	};

	const auto loop = std::make_shared<Loop>();
	loop->pFunction = &function;
	loop->count = count;
	loop->grain = grain;
	loop->rangeCount = count / grain + (count % grain != 0 ? 1 : 0);

	const auto runRanges = [loop]()
		{
			std::unique_lock lock(loop->mutex);

			while (loop->nextRange < loop->rangeCount)
			{
				const size_t begin = loop->nextRange++ * loop->grain;
				const size_t end = begin + std::min(loop->grain, loop->count - begin);
				loop->runningRanges++;

				lock.unlock();

				std::exception_ptr exception;

				try
				{
					(*loop->pFunction)(begin, end);
				}
				catch (...)
				{
					exception = std::current_exception();
				}

				lock.lock();

				if (exception)
				{
					if (!loop->exception)
						loop->exception = exception;

					loop->nextRange = loop->rangeCount;
				}

				loop->runningRanges--;
			}

			if (loop->runningRanges == 0)
				loop->rangeEnded.notify_all();
		};

	// helpers have the priority of the calling job, so that background work stays within its limit
	const size_t helperCount = std::min<size_t>(loop->rangeCount - 1, m_workerCount);

	std::vector<Job<void>> helpers;
	helpers.reserve(helperCount);

	for (size_t i = 0; i < helperCount; i++)
		helpers.push_back(Run(runRanges, t_priority));

	runRanges();

	std::exception_ptr exception;

	{
		std::unique_lock lock(loop->mutex);
		loop->rangeEnded.wait(lock, [&loop]() { return loop->runningRanges == 0; });

		exception = loop->exception;
	}

	// nothing is left to do for those which did not start
	for (Job<void>& helper : helpers)
		helper.Cancel();

	if (exception)
		std::rethrow_exception(exception);
}

void JobSystem::RunOnMainThread(std::move_only_function<void()> function)
{
	THROW_INTERNAL_ERROR_IF("Main thread function is empty", !function);

	const std::lock_guard lock(m_core->mutex);

	// a dropped function is destroyed with the parameter, after the lock was released
	if (m_core->isStopping)
		return;

	m_core->mainFunctions.push_back(std::move(function));
	m_core->addedMainFunctions++;
}

void JobSystem::UpdateMainThread(float budgetSeconds)
{
	THROW_OBJECT_STATE_ERROR_IF("UpdateMainThread may only be called by the thread which created the job system", std::this_thread::get_id() != m_mainThread);

	const auto start = std::chrono::steady_clock::now();

	std::unique_lock lock(m_core->mutex);

	// counted instead of the queue size, since a function may call this method again
	const unsigned long long end = m_core->addedMainFunctions;

	while (m_core->takenMainFunctions < end)
	{
		{
			std::move_only_function<void()> function = std::move(m_core->mainFunctions.front());
			m_core->mainFunctions.pop_front();
			m_core->takenMainFunctions++;

			lock.unlock();

			function();
		}

		if (std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() >= budgetSeconds)
			return;

		lock.lock();
	}
}

void JobSystem::Submit(const std::shared_ptr<JobDetail::State>& state)
{
	state->core = m_core;

	{
		const std::lock_guard lock(m_core->mutex);

		if (!m_core->isStopping)
		{
			auto& queue = state->priority == JobPriority::Normal ? m_core->normalJobs : m_core->backgroundJobs;
			queue.push_back(state);

			m_core->workAvailable.notify_one();
			return;
		}

		state->status = Status::Cancelling;
	}

	FinishCancel(*state);
}

void JobSystem::Stop()
{
	std::deque<std::shared_ptr<State>> normalJobs;
	std::deque<std::shared_ptr<State>> backgroundJobs;
	std::deque<std::move_only_function<void()>> mainFunctions;
	std::vector<std::shared_ptr<State>> cancelledJobs;

	{
		const std::lock_guard lock(m_core->mutex);

		m_core->isStopping = true;

		normalJobs.swap(m_core->normalJobs);
		backgroundJobs.swap(m_core->backgroundJobs);
		mainFunctions.swap(m_core->mainFunctions);
		m_core->takenMainFunctions = m_core->addedMainFunctions;

		for (const auto* queue : { &normalJobs, &backgroundJobs })
			for (const std::shared_ptr<State>& state : *queue)
				if (state->status == Status::Queued)
				{
					state->status = Status::Cancelling;
					cancelledJobs.push_back(state);
				}
	}

	m_core->workAvailable.notify_all();

	// running jobs may wait for these, so they are ended before waiting for the running ones
	for (const std::shared_ptr<State>& state : cancelledJobs)
		FinishCancel(*state);

	mainFunctions.clear();

	{
		std::unique_lock lock(m_core->mutex);
		m_core->jobEnded.wait(lock, [this]() { return m_core->runningJobs == 0; });
	}

	for (std::thread& worker : m_workers)
		worker.join();

	m_workers.clear();
}
