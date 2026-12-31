#pragma once
#include "CPUProfiler.h"
#include "GPUProfiler.h"

#include <functional>

class Graphics;

class Profiler
{
public:
	void Initialize(Graphics& graphics);

public:
	// deltaTime is the duration of the previous frame in seconds
	void BeginFrame(float deltaTime);

	// overlay, and the performance window if visible. drawSettings adds controls at the top of that window
	void Draw(bool visible, const std::function<void()>& drawSettings = {});

public:
	CPUProfiler& GetCPUProfiler();
	GPUProfiler& GetGPUProfiler();

private:
	void DrawOverlay() const;
	void DrawWindow(const std::function<void()>& drawSettings) const;
	void DrawCPUTable() const;
	void DrawCPURows(int parent) const;
	void DrawGPUTable() const;

private:
	static constexpr float publishPeriod = 0.5f; // seconds

	CPUProfiler m_cpuProfiler;
	GPUProfiler m_gpuProfiler;

	float m_timeSincePublish = 0.0f;
};
