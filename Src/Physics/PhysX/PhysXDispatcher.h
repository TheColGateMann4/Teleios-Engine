#pragma once
#include "Includes/CppIncludes.h"

#include <physx/PxPhysicsAPI.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

// runs the tasks of a simulation on worker threads and on the thread which waits for it. A step is mostly a chain of
// tiny tasks. With a caller which only waits, steps of 0.3 ms took up to 21 ms now and then, all of it waiting for the
// workers. It still has to wait when a worker is paused in the middle of a task
class PhysXDispatcher : public physx::PxCpuDispatcher
{
public:
	explicit PhysXDispatcher(unsigned int workerCount);
	PhysXDispatcher(const PhysXDispatcher&) = delete;
	PhysXDispatcher& operator=(const PhysXDispatcher&) = delete;
	virtual ~PhysXDispatcher() override;

public:
	virtual void submitTask(physx::PxBaseTask& task) override;
	virtual physx::PxU32 getWorkerCount() const override;

	// takes part until no task is left. Only for the thread which started the simulation
	void RunUntilDone();

private:
	void RunWorker();

	// the lock has to be held and a task queued
	void RunNext(std::unique_lock<std::mutex>& lock);
	void Stop();

private:
	std::mutex m_mutex;
	std::condition_variable m_taskQueued; // for the workers
	std::condition_variable m_callerWake;
	std::deque<physx::PxBaseTask*> m_tasks;
	std::vector<std::thread> m_workers;
	size_t m_unfinishedCount = 0; // queued and running ones
	bool m_isCallerWaiting = false;
	bool m_isStopping = false;
};
