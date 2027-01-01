#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include <Unknwn.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// releases COM objects on a thread of its own. The last release of a large resource can take many milliseconds,
// which no budget of the main thread can split
class ReleaseThread
{
public:
	ReleaseThread() = default;
	ReleaseThread(const ReleaseThread&) = delete;
	ReleaseThread& operator=(const ReleaseThread&) = delete;

	// releases what waits, then ends the thread
	~ReleaseThread();

public:
	// takes over the reference. The thread starts with the first one
	void Add(Microsoft::WRL::ComPtr<IUnknown> object);

	// how many objects are not released yet
	size_t GetPendingCount();

	void WaitUntilEmpty();

private:
	void Run();

private:
	std::mutex m_mutex;
	std::condition_variable m_added;
	std::condition_variable m_released;
	std::deque<Microsoft::WRL::ComPtr<IUnknown>> m_objects;
	size_t m_pendingCount = 0;
	bool m_isStopping = false;
	std::thread m_thread;
};
