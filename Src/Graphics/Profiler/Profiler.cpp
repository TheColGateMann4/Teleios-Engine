#include "Profiler.h"

#include <imgui.h>

#include <cstdint>

namespace
{
	bool BeginStepTable(const char* id)
	{
		if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
			return false;

		ImGui::TableSetupColumn("Step", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Average ms", ImGuiTableColumnFlags_WidthFixed, 90.0f);
		ImGui::TableSetupColumn("Max ms", ImGuiTableColumnFlags_WidthFixed, 90.0f);
		ImGui::TableHeadersRow();

		return true;
	}

	// fills the number columns of the current row
	void DrawTimes(const StepStatistics& statistics)
	{
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", statistics.average);
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", statistics.maximum);
	}
}

void Profiler::Initialize(Graphics& graphics)
{
	m_gpuProfiler.Initialize(graphics);
}

void Profiler::BeginFrame(float deltaTime)
{
	m_cpuProfiler.BeginFrame(deltaTime);

	m_timeSincePublish += deltaTime;

	if (m_timeSincePublish >= publishPeriod)
	{
		m_cpuProfiler.Publish();
		m_gpuProfiler.Publish();

		m_timeSincePublish = 0.0f;
	}
}

void Profiler::Draw(bool visible, const std::function<void()>& drawSettings)
{
	DrawOverlay();

	if (visible)
		DrawWindow(drawSettings);
}

CPUProfiler& Profiler::GetCPUProfiler()
{
	return m_cpuProfiler;
}

GPUProfiler& Profiler::GetGPUProfiler()
{
	return m_gpuProfiler;
}

void Profiler::DrawOverlay() const
{
	const float frameTime = m_cpuProfiler.GetTotal().average;

	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
	ImGui::SetNextWindowBgAlpha(0.0f);
	ImGui::PushStyleColor(ImGuiCol_Border, 0);

	static constexpr ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoInputs |
		ImGuiWindowFlags_NoNav |
		ImGuiWindowFlags_NoFocusOnAppearing |
		ImGuiWindowFlags_NoNav;

	if (ImGui::Begin("Profiler", nullptr, flags))
	{
		ImGui::Text("FPS: %.1f", frameTime > 0.0f ? 1000.0f / frameTime : 0.0f);
		ImGui::Text("CPU: %.2f ms", m_cpuProfiler.GetWork().average);
		ImGui::Text("GPU: %.2f ms", m_gpuProfiler.GetTotal().average);
	}

	ImGui::End();

	ImGui::PopStyleColor();
}

void Profiler::DrawWindow(const std::function<void()>& drawSettings) const
{
	ImGui::SetNextWindowPos(ImVec2(10.0f, 80.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(440.0f, 640.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Performance"))
	{
		if (drawSettings)
			drawSettings();

		ImGui::Text("Frame: %.2f ms, max %.2f ms", m_cpuProfiler.GetTotal().average, m_cpuProfiler.GetTotal().maximum);
		ImGui::Text("CPU work: %.2f ms, max %.2f ms", m_cpuProfiler.GetWork().average, m_cpuProfiler.GetWork().maximum);
		ImGui::Text("GPU: %.2f ms, max %.2f ms", m_gpuProfiler.GetTotal().average, m_gpuProfiler.GetTotal().maximum);
		ImGui::TextDisabled("Averages and maximums of the last %.1f s", publishPeriod);

		if (ImGui::CollapsingHeader("CPU", ImGuiTreeNodeFlags_DefaultOpen))
			DrawCPUTable();

		if (ImGui::CollapsingHeader("GPU", ImGuiTreeNodeFlags_DefaultOpen))
			DrawGPUTable();
	}

	ImGui::End();
}

void Profiler::DrawCPUTable() const
{
	if (!BeginStepTable("CPUSteps"))
		return;

	DrawCPURows(-1);

	// time not covered by any step
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TreeNodeEx("Other", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
	DrawTimes(m_cpuProfiler.GetOther());

	ImGui::EndTable();
}

void Profiler::DrawCPURows(int parent) const
{
	const std::vector<CPUProfiler::Node>& nodes = m_cpuProfiler.GetNodes();

	for (int index = 0; index < static_cast<int>(nodes.size()); index++)
	{
		const CPUProfiler::Node& node = nodes[static_cast<size_t>(index)];

		if (node.parent != parent)
			continue;

		bool hasChildren = false;

		for (const CPUProfiler::Node& other : nodes)
			if (other.parent == index)
				hasChildren = true;

		ImGui::TableNextRow();
		ImGui::TableNextColumn();

		if (node.isWait)
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));

		const ImGuiTreeNodeFlags flags = hasChildren ?
			ImGuiTreeNodeFlags_DefaultOpen :
			ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

		const bool open = ImGui::TreeNodeEx(reinterpret_cast<const void*>(static_cast<intptr_t>(index)), flags, "%s", node.name);

		DrawTimes(node.statistics);

		if (node.isWait)
			ImGui::PopStyleColor();

		if (hasChildren && open)
		{
			DrawCPURows(index);
			ImGui::TreePop();
		}
	}
}

void Profiler::DrawGPUTable() const
{
	if (!BeginStepTable("GPUSteps"))
		return;

	for (const GPUProfiler::Step& step : m_gpuProfiler.GetSteps())
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(step.name);
		DrawTimes(step.statistics);
	}

	ImGui::EndTable();
}
