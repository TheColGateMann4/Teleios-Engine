#include "CPUProfiler.h"

#include "Macros/ErrorMacros.h"

#include <intrin.h>

#include <algorithm>
#include <cstring>

namespace
{
	// Windows counts them with the same clock as __rdtsc
	std::uint64_t GetThreadCycles()
	{
		ULONG64 cycles = 0;
		QueryThreadCycleTime(GetCurrentThread(), &cycles);

		return cycles;
	}
}

void CPUProfiler::BeginStep(const char* name, bool isWait)
{
	const int parent = m_openNodes.empty() ? -1 : m_openNodes.back();

	int index = 0;

	for (; index < static_cast<int>(m_nodes.size()); index++)
		if (m_nodes[static_cast<size_t>(index)].parent == parent && std::strcmp(m_nodes[static_cast<size_t>(index)].name, name) == 0)
			break;

	if (index == static_cast<int>(m_nodes.size()))
	{
		Node node;
		node.name = name;
		node.parent = parent;
		node.isWait = isWait;

		m_nodes.push_back(node);
	}

	m_openNodes.push_back(index);

	if (m_nodes[static_cast<size_t>(index)].isWait)
		m_nodes[static_cast<size_t>(index)].startCycles = GetThreadCycles();

	m_nodes[static_cast<size_t>(index)].start = std::chrono::steady_clock::now();
}

void CPUProfiler::EndStep()
{
	const auto now = std::chrono::steady_clock::now();

	THROW_OBJECT_STATE_ERROR_IF("Tried to end a CPU step while none is open", m_openNodes.empty());

	Node& node = m_nodes[static_cast<size_t>(m_openNodes.back())];
	node.frameTime += std::chrono::duration<float, std::milli>(now - node.start).count();

	// drivers wait by spinning too
	if (node.isWait)
		m_waitCycles += GetThreadCycles() - node.startCycles;

	m_openNodes.pop_back();
}

void CPUProfiler::BeginFrame(float deltaTime)
{
	const std::uint64_t cycles = GetThreadCycles();
	const std::uint64_t clock = __rdtsc();

	// there is no previous frame on the first call
	if (m_started)
	{
		const float totalTime = deltaTime * 1000.0f;
		float waitTime = 0.0f;
		float topLevelTime = 0.0f;

		for (Node& node : m_nodes)
		{
			node.statistics.Add(node.frameTime);

			if (node.isWait)
				waitTime += node.frameTime;

			if (node.parent == -1)
				topLevelTime += node.frameTime;
		}

		m_total.Add(totalTime);
		m_work.Add(totalTime - waitTime);
		m_lastWork = totalTime - waitTime;

		// signed, a cycle count may be a little off
		const double running = static_cast<double>(static_cast<std::int64_t>(cycles - m_frameCycles - m_waitCycles));
		m_lastRunning = static_cast<float>((std::max)(running, 0.0) / static_cast<double>((std::max)(clock - m_frameClock, std::uint64_t{ 1 })) * totalTime);
		m_other.Add(std::max(totalTime - topLevelTime, 0.0f));

		m_frameCount++;
	}

	m_started = true;
	m_frameCycles = cycles;
	m_frameClock = clock;
	m_waitCycles = 0;

	for (Node& node : m_nodes)
	{
		node.lastFrameTime = node.frameTime;
		node.frameTime = 0.0f;
	}
}

void CPUProfiler::Publish()
{
	for (Node& node : m_nodes)
		node.statistics.Publish(m_frameCount);

	m_total.Publish(m_frameCount);
	m_work.Publish(m_frameCount);
	m_other.Publish(m_frameCount);

	m_frameCount = 0;
}

float CPUProfiler::GetLastWork() const
{
	return m_lastWork;
}

float CPUProfiler::GetLastRunning() const
{
	return m_lastRunning;
}

const std::vector<CPUProfiler::Node>& CPUProfiler::GetNodes() const
{
	return m_nodes;
}

const StepStatistics& CPUProfiler::GetTotal() const
{
	return m_total;
}

const StepStatistics& CPUProfiler::GetWork() const
{
	return m_work;
}

const StepStatistics& CPUProfiler::GetOther() const
{
	return m_other;
}
