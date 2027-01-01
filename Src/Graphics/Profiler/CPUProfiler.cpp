#include "CPUProfiler.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cstring>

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

	m_nodes[static_cast<size_t>(index)].start = std::chrono::steady_clock::now();
}

void CPUProfiler::EndStep()
{
	const auto now = std::chrono::steady_clock::now();

	THROW_OBJECT_STATE_ERROR_IF("Tried to end a CPU step while none is open", m_openNodes.empty());

	Node& node = m_nodes[static_cast<size_t>(m_openNodes.back())];
	node.frameTime += std::chrono::duration<float, std::milli>(now - node.start).count();

	m_openNodes.pop_back();
}

void CPUProfiler::BeginFrame(float deltaTime)
{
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
		m_other.Add(std::max(totalTime - topLevelTime, 0.0f));

		m_frameCount++;
	}

	m_started = true;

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
