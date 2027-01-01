#pragma once
#include "Includes/CppIncludes.h"

#include "StepStatistics.h"

class CPUProfiler
{
public:
	struct Node
	{
		const char* name = nullptr; // not copied, so it must have static lifetime
		int parent = -1;
		bool isWait = false;
		std::chrono::steady_clock::time_point start;
		std::uint64_t startCycles = 0; // of the thread, only for waits
		float frameTime = 0.0f;
		float lastFrameTime = 0.0f; // of the whole previous frame
		StepStatistics statistics;
	};

public:
	// name must have static lifetime
	void BeginStep(const char* name, bool isWait = false);
	void EndStep();

	// deltaTime is the duration of the previous frame in seconds
	void BeginFrame(float deltaTime);
	void Publish();

public:
	const std::vector<Node>& GetNodes() const;
	const StepStatistics& GetTotal() const;
	const StepStatistics& GetWork() const;
	const StepStatistics& GetOther() const;

	// work of the previous frame in milliseconds, without waits. 0 before there is one
	float GetLastWork() const;

	// how long the thread had a processor outside of waits in the previous frame, in milliseconds. Much less than the
	// work means that it waited for other threads, or that Windows paused it
	float GetLastRunning() const;

private:
	std::vector<Node> m_nodes;
	std::vector<int> m_openNodes; // indices, since m_nodes grows
	StepStatistics m_total;
	StepStatistics m_work;
	StepStatistics m_other;
	unsigned int m_frameCount = 0;
	float m_lastWork = 0.0f;
	float m_lastRunning = 0.0f;
	std::uint64_t m_frameCycles = 0; // of the thread and of the clock, at the start of the frame
	std::uint64_t m_frameClock = 0;
	std::uint64_t m_waitCycles = 0;
	bool m_started = false;
};

class CPUProfilerScope
{
public:
	CPUProfilerScope(CPUProfiler& profiler, const char* name, bool isWait = false)
		:
		m_profiler(profiler)
	{
		m_profiler.BeginStep(name, isWait);
	}

	CPUProfilerScope(const CPUProfilerScope&) = delete;
	CPUProfilerScope& operator=(const CPUProfilerScope&) = delete;

	~CPUProfilerScope()
	{
		m_profiler.EndStep();
	}

private:
	CPUProfiler& m_profiler;
};
