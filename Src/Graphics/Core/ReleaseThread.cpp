#include "ReleaseThread.h"

ReleaseThread::~ReleaseThread()
{
	{
		const std::lock_guard lock(m_mutex);
		m_isStopping = true;
	}

	m_added.notify_one();

	if (m_thread.joinable())
		m_thread.join();
}

void ReleaseThread::Add(Microsoft::WRL::ComPtr<IUnknown> object)
{
	{
		const std::lock_guard lock(m_mutex);

		if (!m_thread.joinable())
			m_thread = std::thread(&ReleaseThread::Run, this);

		m_objects.push_back(std::move(object));
		m_pendingCount++;
	}

	m_added.notify_one();
}

size_t ReleaseThread::GetPendingCount()
{
	const std::lock_guard lock(m_mutex);

	return m_pendingCount;
}

void ReleaseThread::WaitUntilEmpty()
{
	std::unique_lock lock(m_mutex);

	m_released.wait(lock, [this]() { return m_pendingCount == 0; });
}

void ReleaseThread::Run()
{
	std::unique_lock lock(m_mutex);

	while (true)
	{
		m_added.wait(lock, [this]() { return m_isStopping || !m_objects.empty(); });

		if (m_objects.empty())
			return;

		Microsoft::WRL::ComPtr<IUnknown> object = std::move(m_objects.front());
		m_objects.pop_front();

		// the main thread goes on adding meanwhile
		lock.unlock();
		object.Reset();
		lock.lock();

		m_pendingCount--;

		if (m_pendingCount == 0)
			m_released.notify_all();
	}
}
