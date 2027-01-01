#include "SampleReport.h"

#include "Macros/ErrorMacros.h"
#include "Graphics/Upscaling/Upscaler.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>

namespace
{
	constexpr float warmUp = 3.0f;
	constexpr float lateFrameTime = 1.5f * 1000.0f / 144.0f; // in ms, half a refresh too late means that one was missed
}

std::string GetUpscalingDetails(Graphics& graphics)
{
	UpscalingSystem& upscaling = graphics.GetUpscaling();
	const UpscalerConfiguration* const configuration = upscaling.GetConfiguration();

	char text[256];

	if (configuration == nullptr)
	{
		const std::string& status = upscaling.GetStatusText();

		std::snprintf(text, sizeof(text), "upscaler none, render %ux%u, output %ux%u",
			graphics.GetRenderWidth(), graphics.GetRenderHeight(), graphics.GetWidth(), graphics.GetHeight());

		return status.empty() ? std::string(text) : std::string(text) + ", " + status;
	}

	const UpscalerQuality quality = configuration->quality;
	const DlssPreset preset = configuration->settings.dlss.presets[DlssSettings::GetPresetIndex(quality)];

	std::snprintf(text, sizeof(text), "upscaler %s %s preset %s, render %ux%u, output %ux%u, upscaler memory %.1f MB",
		GetName(configuration->settings.type), GetName(quality), GetName(preset), graphics.GetRenderWidth(), graphics.GetRenderHeight(),
		graphics.GetWidth(), graphics.GetHeight(), static_cast<double>(upscaling.GetActiveUpscaler()->GetStatistics().gpuMemory) / (1024.0 * 1024.0));

	return text;
}

std::string GetWindowDetails(const Graphics& graphics, bool isFullscreen)
{
	char text[96];

	std::snprintf(text, sizeof(text), "%s %ux%u, vsync %s", isFullscreen ? "fullscreen" : "window",
		graphics.GetWidth(), graphics.GetHeight(), graphics.GetVSync() ? "on" : "off");

	return text;
}

SampleReport::SampleReport(std::string_view commandLine)
{
	constexpr std::string_view argument = "-report ";

	const size_t found = commandLine.find(argument);

	if (found == std::string_view::npos)
		return;

	const size_t begin = (std::min)(commandLine.find_first_not_of(' ', found + argument.size()), commandLine.size());
	const std::from_chars_result result = std::from_chars(commandLine.data() + begin, commandLine.data() + commandLine.size(), m_duration);

	THROW_INTERNAL_ERROR_IF("\"-report\" needs a number of seconds", result.ec != std::errc{} || !(m_duration > 0.0f));
}

bool SampleReport::Update(Graphics& graphics, float deltaTime)
{
	if (m_duration <= 0.0f)
		return false;

	m_time += deltaTime;

	if (m_time < warmUp)
		return false;

	const float frameTime = deltaTime * 1000.0f;

	m_frameSum += frameTime;
	m_frameMaximum = (std::max)(m_frameMaximum, frameTime);
	m_frameCount++;

	if (frameTime > lateFrameTime)
		m_lateFrames++;

	// of the frame before, the same which deltaTime is of
	m_work.push_back(graphics.GetProfiler().GetCPUProfiler().GetLastWork());

	// the profiler publishes every half second, the first values still contain the warm-up
	if (m_time >= warmUp + 0.5f)
	{
		const CPUProfiler& cpu = graphics.GetProfiler().GetCPUProfiler();

		AddRow("CPU work", false, cpu.GetWork());

		for (const CPUProfiler::Node& node : cpu.GetNodes())
			AddRow(node.name, false, node.statistics);

		const GPUProfiler& gpu = graphics.GetProfiler().GetGPUProfiler();

		AddRow("GPU frame", true, gpu.GetTotal());

		for (const GPUProfiler::Step& step : gpu.GetSteps())
			AddRow(step.name, true, step.statistics);
	}

	if (m_time < warmUp + m_duration)
		return false;

	m_duration = 0.0f;

	return true;
}

void SampleReport::Print(const std::string& details) const
{
	std::printf("report: %u frames, frame average %.2f ms, maximum %.2f ms, over %.1f ms: %u%s%s\n",
		m_frameCount, m_frameSum / m_frameCount, m_frameMaximum, lateFrameTime, m_lateFrames, details.empty() ? "" : ", ", details.c_str());

	if (!m_work.empty())
	{
		std::vector<float> work = m_work;
		std::ranges::sort(work);

		std::printf("CPU work of a frame: median %.2f ms, 99th percentile %.2f ms, longest %.2f ms\n",
			work[work.size() / 2], work[(work.size() - 1) * 99 / 100], work.back());
	}

	std::vector<Row> rows = m_rows;
	std::ranges::stable_sort(rows, std::ranges::greater{}, [](const Row& row) { return row.sum / row.samples; });

	for (const bool isGpu : { false, true })
	{
		std::string line = isGpu ? "GPU avg/max:" : "CPU avg/max:";

		for (const Row& row : rows)
		{
			const double average = row.sum / row.samples;

			// small rows would only be noise
			if (row.isGpu != isGpu || average < 0.02)
				continue;

			char text[96];
			std::snprintf(text, sizeof(text), " %s %.2f/%.2f,", row.name, average, row.maximum);
			line += text;
		}

		std::printf("%s\n", line.c_str());
	}

	std::fflush(stdout);
}

void SampleReport::AddRow(const char* name, bool isGpu, const StepStatistics& statistics)
{
	auto found = std::ranges::find_if(m_rows, [&](const Row& row) { return row.isGpu == isGpu && std::strcmp(row.name, name) == 0; });

	if (found == m_rows.end())
		found = m_rows.insert(m_rows.end(), { name, isGpu });

	found->sum += statistics.average;
	found->maximum = (std::max)(found->maximum, statistics.maximum);
	found->samples++;
}
