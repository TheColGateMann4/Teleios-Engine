// the job system, alone and as part of the headless application
#include "System/JobSystem.h"
#include "HeadlessApplication.h"
#include "Macros/ErrorMacros.h"

#include <doctest/doctest.h>

#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <mutex>
#include <semaphore>
#include <stdexcept>
#include <thread>

namespace
{
	constexpr std::chrono::seconds timeout(60);

	// ends the program if a test hangs, so that a deadlock fails instead of waiting forever
	class Watchdog
	{
	public:
		Watchdog()
			:
			m_thread([this]()
				{
					std::unique_lock lock(m_mutex);

					if (!m_finished.wait_for(lock, timeout, [this]() { return m_isFinished; }))
					{
						std::fputs("Jobs test timed out, probably a deadlock\n", stderr);
						std::fflush(stderr);
						std::_Exit(1);
					}
				})
		{

		}

		~Watchdog()
		{
			{
				const std::lock_guard lock(m_mutex);
				m_isFinished = true;
			}

			m_finished.notify_all();
			m_thread.join();
		}

	private:
		std::mutex m_mutex;
		std::condition_variable m_finished;
		bool m_isFinished = false;
		std::thread m_thread;
	};

	// keeps all workers busy until it is opened
	class WorkerBlock
	{
	public:
		explicit WorkerBlock(JobSystem& jobs)
			:
			m_started(jobs.GetWorkerCount())
		{
			for (unsigned int i = 0; i < jobs.GetWorkerCount(); i++)
				m_jobs.push_back(jobs.Run([this]()
					{
						m_started.count_down();
						m_open.wait();
					}));

			m_started.wait();
		}

		~WorkerBlock()
		{
			Open();
		}

		void Open()
		{
			if (!m_isOpen)
			{
				m_isOpen = true;
				m_open.count_down();

				for (const Job<void>& job : m_jobs)
					job.Wait();
			}
		}

	private:
		std::latch m_started;
		std::latch m_open{ 1 };
		std::vector<Job<void>> m_jobs;
		bool m_isOpen = false;
	};

	class JobsApplication : public HeadlessApplication
	{
	public:
		using HeadlessApplication::jobs;
		using HeadlessApplication::scene;
	};

	struct MoveOnly
	{
		explicit MoveOnly(int value_) : value(value_) {}
		MoveOnly(MoveOnly&&) = default;
		MoveOnly(const MoveOnly&) = delete;

		int value;
	};

	// runs its function when the last copy of a capture is destroyed
	std::shared_ptr<void> OnDestruction(std::function<void()> function)
	{
		return std::shared_ptr<void>(nullptr, [function = std::move(function)](void*) { function(); });
	}

	int SumTree(JobSystem& jobs, unsigned int depth, JobPriority priority)
	{
		if (depth == 0)
			return 1;

		Job<int> left = jobs.Run([&jobs, depth, priority]() { return SumTree(jobs, depth - 1, priority); }, priority);
		Job<int> right = jobs.Run([&jobs, depth, priority]() { return SumTree(jobs, depth - 1, priority); }, priority);

		return left.Get() + right.Get();
	}

	void CheckCoverage(JobSystem& jobs, size_t count, size_t grain)
	{
		std::vector<std::atomic<int>> visits(count);
		std::atomic<bool> isTooLarge = false;

		jobs.ParallelFor(count, grain, [&](size_t begin, size_t end)
			{
				if (end <= begin || end - begin > grain)
					isTooLarge = true;

				for (size_t i = begin; i < end; i++)
					visits[i]++;
			});

		CHECK_FALSE(isTooLarge);

		size_t wrongCount = 0;

		for (const std::atomic<int>& visit : visits)
			if (visit != 1)
				wrongCount++;

		CHECK(wrongCount == 0);
	}
}

TEST_SUITE("Jobs")
{
	TEST_CASE("Jobs return results")
	{
		const Watchdog watchdog;
		JobSystem jobs(3);

		CHECK(jobs.GetWorkerCount() == 3);
		CHECK(JobSystem().GetWorkerCount() >= 1);

		Job<int> number = jobs.Run([]() { return 42; });
		const Job<int> copy = number;

		CHECK(number.Get() == 42);
		CHECK(copy.Get() == 42);
		CHECK(&copy.Get() == &number.Get());
		CHECK(number.IsDone());
		CHECK_FALSE(number.HasFailed());
		CHECK_FALSE(number.IsCancelled());
		CHECK_FALSE(number.Cancel());

		Job<MoveOnly> moveOnly = jobs.Run([]() { return MoveOnly(5); }, JobPriority::Background);
		CHECK(moveOnly.Get().value == 5);

		auto value = std::make_unique<int>(7);
		Job<std::unique_ptr<int>> moved = jobs.Run([value = std::move(value)]() mutable { return std::move(value); });
		CHECK(*moved.Get() == 7);

		std::atomic<bool> hasRun = false;
		Job<void> nothing = jobs.Run([&]() { hasRun = true; });
		nothing.Get();
		CHECK(hasRun);

		Job<int> empty;
		CHECK_FALSE(empty.IsValid());
		CHECK_FALSE(empty.IsDone());
		CHECK_FALSE(empty.Cancel());
		CHECK_THROWS_AS(empty.Wait(), ErrorHandler::ObjectStateException);
		CHECK_THROWS_AS(empty.Get(), ErrorHandler::ObjectStateException);
	}

	TEST_CASE("Captures are released when the job is done")
	{
		const Watchdog watchdog;
		JobSystem jobs(2);

		const auto captured = std::make_shared<int>(1);
		const Job<void> job = jobs.Run([captured]() {});
		job.Wait();

		CHECK(captured.use_count() == 1);
	}

	TEST_CASE("Exceptions reach the one who asks for the result")
	{
		const Watchdog watchdog;
		JobSystem jobs(2);

		Job<int> standard = jobs.Run([]() -> int { throw std::runtime_error("failed"); });
		CHECK_THROWS_AS(standard.Get(), std::runtime_error);
		CHECK_THROWS_AS(standard.Get(), std::runtime_error);
		CHECK(standard.IsDone());
		CHECK(standard.HasFailed());

		Job<void> engine = jobs.Run([]() { THROW_INTERNAL_ERROR("failed"); });
		engine.Wait();
		CHECK(engine.HasFailed());
		CHECK_THROWS_AS(engine.Get(), ErrorHandler::InternalException);

		// the workers are still there
		CHECK(jobs.Run([]() { return 1; }).Get() == 1);
	}

	TEST_CASE("A job which has not started can be cancelled")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);
		WorkerBlock block(jobs);

		std::atomic<bool> hasRun = false;
		std::atomic<bool> isCompleted = false;
		const auto captured = std::make_shared<int>(1);

		Job<void> job = jobs.Run([&hasRun, captured]() { hasRun = true; }, [&](Job<void>&) { isCompleted = true; });

		CHECK_FALSE(job.IsDone());
		CHECK(job.Cancel());
		CHECK(captured.use_count() == 1);
		CHECK(job.IsDone());
		CHECK(job.IsCancelled());
		CHECK_FALSE(job.HasFailed());
		CHECK_FALSE(job.Cancel());
		job.Wait();
		CHECK_THROWS_AS(job.Get(), ErrorHandler::ObjectStateException);

		block.Open();
		jobs.Run([]() {}).Wait();
		jobs.UpdateMainThread(1.0f);

		CHECK_FALSE(hasRun);
		CHECK_FALSE(isCompleted);
	}

	TEST_CASE("A running job can't be cancelled")
	{
		const Watchdog watchdog;
		std::latch started(1);
		std::latch open(1);
		JobSystem jobs(1);

		Job<int> job = jobs.Run([&]()
			{
				started.count_down();
				open.wait();
				return 3;
			});

		started.wait();
		CHECK_FALSE(job.Cancel());
		open.count_down();

		CHECK(job.Get() == 3);
	}

	TEST_CASE("Jobs can wait for jobs with a single worker")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);

		CHECK(jobs.Run([&]() { return SumTree(jobs, 6, JobPriority::Normal); }).Get() == 64);
		CHECK(jobs.Run([&]() { return SumTree(jobs, 4, JobPriority::Background); }, JobPriority::Background).Get() == 16);
		CHECK(jobs.Run([&]() { return SumTree(jobs, 4, JobPriority::Background); }).Get() == 16);
		CHECK(jobs.Run([&]() { return SumTree(jobs, 4, JobPriority::Normal); }, JobPriority::Background).Get() == 16);
	}

	TEST_CASE("Waiting runs only the awaited job")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);
		WorkerBlock block(jobs);

		std::atomic<bool> hasUnrelatedRun = false;
		const Job<void> unrelated = jobs.Run([&]() { hasUnrelatedRun = true; }, JobPriority::Background);
		const Job<std::thread::id> awaited = jobs.Run([]() { return std::this_thread::get_id(); });

		CHECK(awaited.Get() == std::this_thread::get_id());
		CHECK_FALSE(hasUnrelatedRun);
		CHECK_FALSE(unrelated.IsDone());
	}

	TEST_CASE("Many jobs from several threads")
	{
		const Watchdog watchdog;
		JobSystem jobs(4);
		std::atomic<int> sum = 0;

		{
			std::vector<std::jthread> threads;

			for (int thread = 0; thread < 4; thread++)
				threads.emplace_back([&jobs, &sum]()
					{
						std::vector<Job<int>> started;

						for (int i = 0; i < 500; i++)
							started.push_back(jobs.Run([&sum, i]() { sum++; return i; }, i % 3 == 0 ? JobPriority::Background : JobPriority::Normal));

						int total = 0;

						for (const Job<int>& job : started)
							total += job.Get();

						sum += total;
					});
		}

		CHECK(sum == 4 * (500 + 500 * 499 / 2));
	}

	TEST_CASE("Normal jobs are taken before background jobs")
	{
		const Watchdog watchdog;
		std::latch ended(2);
		std::vector<std::string> order;
		JobSystem jobs(1);
		WorkerBlock block(jobs);

		jobs.Run([&]() { order.push_back("background"); ended.count_down(); }, JobPriority::Background);
		jobs.Run([&]() { order.push_back("normal"); ended.count_down(); });

		block.Open();
		ended.wait();

		CHECK(order == std::vector<std::string>{ "normal", "background" });
	}

	TEST_CASE("Background jobs leave a worker for short ones")
	{
		const Watchdog watchdog;
		std::counting_semaphore<16> started(0);
		std::latch open(1);
		std::binary_semaphore normalEnded(0);
		std::atomic<int> running = 0;
		std::atomic<int> peak = 0;
		JobSystem jobs(3);
		std::vector<Job<void>> background;

		for (int i = 0; i < 6; i++)
			background.push_back(jobs.Run([&]()
				{
					const int now = ++running;
					int previous = peak;

					while (previous < now && !peak.compare_exchange_weak(previous, now));

					started.release();
					open.wait();
					running--;
				}, JobPriority::Background));

		CHECK(started.try_acquire_for(timeout / 2));
		CHECK(started.try_acquire_for(timeout / 2));

		// without the limit all workers would be blocked, and this one would never run
		jobs.Run([&]() { normalEnded.release(); });
		CHECK(normalEnded.try_acquire_for(timeout / 2));
		CHECK(peak == 2);

		open.count_down();

		for (const Job<void>& job : background)
			job.Wait();

		std::binary_semaphore singleEnded(0);
		JobSystem single(1);
		single.Run([&]() { singleEnded.release(); }, JobPriority::Background);
		CHECK(singleEnded.try_acquire_for(timeout / 2));
	}

	TEST_CASE("ParallelFor covers every index once")
	{
		const Watchdog watchdog;
		JobSystem jobs(4);

		CheckCoverage(jobs, 0, 1);
		CheckCoverage(jobs, 1, 1);
		CheckCoverage(jobs, 1000, 1);
		CheckCoverage(jobs, 1000, 7);
		CheckCoverage(jobs, 1000, 1000);
		CheckCoverage(jobs, 5, std::numeric_limits<size_t>::max());

		CHECK_THROWS_AS(jobs.ParallelFor(1, 0, [](size_t, size_t) {}), ErrorHandler::InternalException);
	}

	TEST_CASE("ParallelFor works inside of a job and with busy workers")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);

		jobs.Run([&]() { CheckCoverage(jobs, 100, 3); }).Get();
		jobs.Run([&]() { CheckCoverage(jobs, 100, 3); }, JobPriority::Background).Get();

		jobs.Run([&]()
			{
				std::atomic<int> visits = 0;

				jobs.ParallelFor(8, 1, [&](size_t, size_t)
					{
						jobs.ParallelFor(8, 1, [&](size_t, size_t) { visits++; });
					});

				CHECK(visits == 64);
			}).Get();

		WorkerBlock block(jobs);
		CheckCoverage(jobs, 100, 3);
	}

	TEST_CASE("ParallelFor rethrows and skips what did not start")
	{
		const Watchdog watchdog;

		{
			JobSystem jobs(1);
			WorkerBlock block(jobs);
			int rangeCount = 0;

			CHECK_THROWS_AS(jobs.ParallelFor(100, 1, [&](size_t, size_t)
				{
					rangeCount++;
					THROW_INTERNAL_ERROR("failed");
				}), ErrorHandler::InternalException);

			CHECK(rangeCount == 1);
		}

		JobSystem jobs(4);
		std::atomic<int> running = 0;

		CHECK_THROWS_AS(jobs.ParallelFor(1000, 1, [&](size_t begin, size_t)
			{
				running++;

				if (begin == 10)
				{
					running--;
					throw std::runtime_error("failed");
				}

				running--;
			}), std::runtime_error);

		CHECK(running == 0);
		CheckCoverage(jobs, 100, 3);
	}

	TEST_CASE("Main thread functions run in order within their budget")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);
		std::vector<int> order;

		jobs.UpdateMainThread(1.0f);

		jobs.RunOnMainThread([&]() { order.push_back(1); });
		jobs.RunOnMainThread([&]() { order.push_back(2); });
		jobs.RunOnMainThread([&]()
			{
				order.push_back(3);
				jobs.RunOnMainThread([&]() { order.push_back(4); });
			});

		// at least one, also without a budget
		jobs.UpdateMainThread(0.0f);
		CHECK(order == std::vector<int>{ 1 });

		// what is added meanwhile waits for the next call
		jobs.UpdateMainThread(1000.0f);
		CHECK(order == std::vector<int>{ 1, 2, 3 });

		jobs.UpdateMainThread(1000.0f);
		CHECK(order == std::vector<int>{ 1, 2, 3, 4 });

		bool hasThrown = false;

		std::thread([&]()
			{
				try
				{
					jobs.UpdateMainThread(1.0f);
				}
				catch (const ErrorHandler::ObjectStateException&)
				{
					hasThrown = true;
				}
			}).join();

		CHECK(hasThrown);
	}

	TEST_CASE("Completions are called on the main thread")
	{
		const Watchdog watchdog;
		JobSystem jobs(3);
		const std::thread::id mainThread = std::this_thread::get_id();
		int sum = 0;
		int failedCount = 0;
		bool isOnMainThread = true;

		const auto completion = [&](Job<int>& job)
			{
				isOnMainThread = isOnMainThread && std::this_thread::get_id() == mainThread;

				if (job.HasFailed())
					failedCount++;
				else
					sum += job.Get();
			};

		const Job<int> first = jobs.Run([]() { return 1; }, completion);
		const Job<int> second = jobs.Run([]() { return 2; }, completion, JobPriority::Background);
		const Job<int> failing = jobs.Run([]() -> int { throw std::runtime_error("failed"); }, completion);

		first.Wait();
		second.Wait();
		failing.Wait();

		CHECK(sum == 0);
		jobs.UpdateMainThread(1000.0f);

		CHECK(sum == 3);
		CHECK(failedCount == 1);
		CHECK(isOnMainThread);
	}

	TEST_CASE("An exception of a main thread function leaves the others queued")
	{
		const Watchdog watchdog;
		JobSystem jobs(1);
		int count = 0;

		jobs.RunOnMainThread([]() { THROW_INTERNAL_ERROR("failed"); });
		jobs.RunOnMainThread([&]() { count++; });

		CHECK_THROWS_AS(jobs.UpdateMainThread(1000.0f), ErrorHandler::InternalException);
		CHECK(count == 0);

		jobs.UpdateMainThread(1000.0f);
		CHECK(count == 1);
	}

	TEST_CASE("Destruction cancels queued jobs and waits for running ones")
	{
		const Watchdog watchdog;
		std::latch started(1);
		std::latch open(1);
		bool hasRunningEnded = false;
		bool hasQueuedRun = false;
		bool hasMainRun = false;
		bool isLateCancelled = false;
		Job<int> running;
		Job<void> queued;
		Job<void> queuedBackground;

		{
			JobSystem jobs(1);

			running = jobs.Run([&]()
				{
					started.count_down();
					open.wait();

					// nothing is accepted anymore
					isLateCancelled = jobs.Run([]() {}).IsCancelled();
					jobs.RunOnMainThread([&]() { hasMainRun = true; });
					hasRunningEnded = true;

					return 8;
				}, [&](Job<int>&) { hasMainRun = true; });

			started.wait();

			// the destructor destroys the function of this job, which lets the running one end
			auto release = OnDestruction([&]() { open.count_down(); });
			queued = jobs.Run([&hasQueuedRun, release = std::move(release)]() { hasQueuedRun = true; });
			queuedBackground = jobs.Run([&]() { hasQueuedRun = true; }, JobPriority::Background);

			jobs.RunOnMainThread([&]() { hasMainRun = true; });
		}

		CHECK(hasRunningEnded);
		CHECK(isLateCancelled);
		CHECK_FALSE(hasQueuedRun);
		CHECK_FALSE(hasMainRun);
		CHECK(running.IsDone());
		CHECK(running.Get() == 8);
		CHECK(queued.IsCancelled());
		CHECK(queuedBackground.IsCancelled());
		CHECK_FALSE(queued.Cancel());
		queued.Wait();
		CHECK_THROWS_AS(queued.Get(), ErrorHandler::ObjectStateException);
	}

	TEST_CASE("The headless application calls completions within a step")
	{
		const Watchdog watchdog;
		JobsApplication application;
		std::vector<std::string> events;

		application.Initialize();
		application.scene.AddSystem(UpdateStage::Normal, "Normal", [&](Scene&, float) { events.push_back("normal system"); });

		const Job<int> job = application.jobs.Run([]() { return 6; }, [&](Job<int>& finished) { events.push_back(std::to_string(finished.Get())); });
		job.Wait();

		CHECK(events.empty());
		application.Step(0.01f);

		CHECK(events == std::vector<std::string>{ "6", "normal system" });
	}
}
