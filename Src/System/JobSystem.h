#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

// Normal jobs are always taken first. Background ones are for long work such as loading
enum class JobPriority
{
	Normal,
	Background
};

class JobSystem;

namespace JobDetail
{
	// shared by the system and the handles, so that handles can outlive the system
	struct Core;

	enum class Status
	{
		Queued,
		Running,
		Cancelling, // the function is being destroyed
		Finished,
		Failed,
		Cancelled
	};

	class State : public std::enable_shared_from_this<State>
	{
	public:
		State() = default;
		State(const State&) = delete;

		// writes to the debug output if nobody looked at a failure
		virtual ~State();

	public:
		virtual void Invoke() = 0;
		virtual void ReleaseFunction() = 0;

	public:
		bool IsDone() const;
		bool HasFailed();
		bool IsCancelled() const;
		bool Cancel();
		void Wait();

		// waits, then throws if there is no result
		void CheckResult();

	public:
		std::shared_ptr<Core> core;
		std::atomic<Status> status = Status::Queued;
		std::atomic<bool> isObserved = false;
		JobPriority priority = JobPriority::Normal;
		std::exception_ptr exception;
		std::move_only_function<void(const std::shared_ptr<State>&)> completion;
	};

	template<class T>
	class TypedState : public State
	{
	public:
		virtual void Invoke() override
		{
			result.emplace(function());
		}

		virtual void ReleaseFunction() override
		{
			function = nullptr;
		}

	public:
		std::move_only_function<T()> function;
		std::optional<T> result;
	};

	template<>
	class TypedState<void> : public State
	{
	public:
		virtual void Invoke() override
		{
			function();
		}

		virtual void ReleaseFunction() override
		{
			function = nullptr;
		}

	public:
		std::move_only_function<void()> function;
	};

	template<class F>
	using Result = std::remove_cvref_t<std::invoke_result_t<std::decay_t<F>&>>;

	// throws if the handle is empty
	void CheckHandle(const State* state);
}

// shared handle of a job, copies refer to the same one
template<class T>
class Job
{
	friend class JobSystem;

public:
	Job() = default;

public:
	bool IsValid() const
	{
		return m_state != nullptr;
	}

	// finished, failed or cancelled
	bool IsDone() const
	{
		return m_state && m_state->IsDone();
	}

	bool HasFailed() const
	{
		return m_state && m_state->HasFailed();
	}

	bool IsCancelled() const
	{
		return m_state && m_state->IsCancelled();
	}

	// true only if the job had not started, then its function never runs
	bool Cancel()
	{
		return m_state && m_state->Cancel();
	}

	// runs the job on the calling thread if it has not started
	void Wait() const
	{
		JobDetail::CheckHandle(m_state.get());

		const auto state = m_state;
		state->Wait();
	}

	// waits, then returns the result or rethrows what the job threw
	std::add_lvalue_reference_t<T> Get() const
	{
		JobDetail::CheckHandle(m_state.get());

		const auto state = m_state;
		state->CheckResult();

		if constexpr (!std::is_void_v<T>)
			return *state->result;
	}

private:
	explicit Job(std::shared_ptr<JobDetail::TypedState<T>> state)
		:
		m_state(std::move(state))
	{

	}

private:
	std::shared_ptr<JobDetail::TypedState<T>> m_state;
};

// worker threads which run jobs, and a queue of functions for the thread which created the system
class JobSystem
{
public:
	JobSystem(const JobSystem&) = delete;
	JobSystem& operator=(const JobSystem&) = delete;

	// 0 leaves two logical processors to the rest of the program
	explicit JobSystem(unsigned int workerCount = 0);

	// cancels what has not started, waits for running jobs and drops queued main thread functions
	~JobSystem();

public:
	unsigned int GetWorkerCount() const;

	// can be called from every thread, also from inside of jobs
	template<class F>
	auto Run(F&& function, JobPriority priority = JobPriority::Normal) -> Job<JobDetail::Result<F>>
	{
		auto state = CreateState(std::forward<F>(function), priority);
		Submit(state);

		return Job<JobDetail::Result<F>>(std::move(state));
	}

	// completion is called by UpdateMainThread after the job finished or failed, not if it was cancelled
	template<class F, class C>
		requires std::invocable<std::decay_t<C>&, Job<JobDetail::Result<F>>&>
	auto Run(F&& function, C&& completion, JobPriority priority = JobPriority::Normal) -> Job<JobDetail::Result<F>>
	{
		using ResultType = JobDetail::Result<F>;

		auto state = CreateState(std::forward<F>(function), priority);

		state->completion = [completion = std::forward<C>(completion)](const std::shared_ptr<JobDetail::State>& finishedState) mutable
			{
				Job<ResultType> job(std::static_pointer_cast<JobDetail::TypedState<ResultType>>(finishedState));
				completion(job);
			};

		Submit(state);

		return Job<ResultType>(std::move(state));
	}

	// splits into ranges of at most grain, the calling thread takes part. Returns when all are done
	// rethrows the first exception, ranges which had not started by then are skipped
	void ParallelFor(size_t count, size_t grain, const std::function<void(size_t begin, size_t end)>& function);

	// can be called from every thread, the functions run in the order they were added
	void RunOnMainThread(std::move_only_function<void()> function);

	// runs queued functions until the budget is used up, at least one, but none which are added meanwhile
	// only the thread which created the system may call it
	void UpdateMainThread(float budgetSeconds);

private:
	template<class F>
	std::shared_ptr<JobDetail::TypedState<JobDetail::Result<F>>> CreateState(F&& function, JobPriority priority)
	{
		auto state = std::make_shared<JobDetail::TypedState<JobDetail::Result<F>>>();
		state->function = std::forward<F>(function);
		state->priority = priority;

		return state;
	}

	void Submit(const std::shared_ptr<JobDetail::State>& state);
	void Stop();

private:
	std::shared_ptr<JobDetail::Core> m_core;
	std::thread::id m_mainThread;
	unsigned int m_workerCount = 0;
	std::vector<std::thread> m_workers;
};
