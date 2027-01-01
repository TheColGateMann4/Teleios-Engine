#include "PhysXDispatcher.h"

PhysXDispatcher::PhysXDispatcher(unsigned int workerCount)
{
	m_workers.reserve(workerCount);

	try
	{
		for (unsigned int i = 0; i < workerCount; i++)
		{
			std::thread& worker = m_workers.emplace_back(&PhysXDispatcher::RunWorker, this);

			SetThreadDescription(worker.native_handle(), (L"Physics worker " + std::to_wstring(i)).c_str());

			// the main thread waits for them, so they go before background work
			SetThreadPriority(worker.native_handle(), THREAD_PRIORITY_ABOVE_NORMAL);
		}
	}
	catch (...)
	{
		Stop();
		throw;
	}
}

PhysXDispatcher::~PhysXDispatcher()
{
	Stop();
}

void PhysXDispatcher::submitTask(physx::PxBaseTask& task)
{
	bool isForCaller = false;
	bool isForWorker = false;

	{
		const std::lock_guard lock(m_mutex);

		m_tasks.push_back(&task);
		m_unfinishedCount++;

		// the thread which submits it takes the next task itself when it is done with its own, so one alone wakes no worker
		isForCaller = m_isCallerWaiting;
		isForWorker = m_tasks.size() > 1;
		m_isCallerWaiting = false;
	}

	if (isForCaller)
		m_callerWake.notify_one();

	if (isForWorker)
		m_taskQueued.notify_one();
}

physx::PxU32 PhysXDispatcher::getWorkerCount() const
{
	return static_cast<physx::PxU32>(m_workers.size());
}

void PhysXDispatcher::RunUntilDone()
{
	std::unique_lock lock(m_mutex);

	while (m_unfinishedCount > 0)
	{
		if (!m_tasks.empty())
		{
			RunNext(lock);
			continue;
		}

		// set again for every wait, a worker can be faster and take the task it was woken for
		m_isCallerWaiting = true;
		m_callerWake.wait(lock);
		m_isCallerWaiting = false;
	}
}

void PhysXDispatcher::RunWorker()
{
	std::unique_lock lock(m_mutex);

	while (true)
	{
		m_taskQueued.wait(lock, [this]() { return m_isStopping || !m_tasks.empty(); });

		if (m_isStopping)
			return;

		RunNext(lock);
	}
}

void PhysXDispatcher::RunNext(std::unique_lock<std::mutex>& lock)
{
	physx::PxBaseTask* const pTask = m_tasks.front();
	m_tasks.pop_front();

	lock.unlock();

	// release submits the tasks which waited for this one, so they are counted before it is done
	pTask->run();
	pTask->release();

	lock.lock();

	m_unfinishedCount--;

	if (m_unfinishedCount == 0)
		m_callerWake.notify_one();
}

void PhysXDispatcher::Stop()
{
	{
		const std::lock_guard lock(m_mutex);
		m_isStopping = true;
	}

	m_taskQueued.notify_all();

	for (std::thread& worker : m_workers)
		worker.join();

	m_workers.clear();
}
