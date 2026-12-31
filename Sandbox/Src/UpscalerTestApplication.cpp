#include "UpscalerTestApplication.h"

#include "Networking/NetworkSampleHeadless.h" // console output
#include "Graphics/Upscaling/Upscaler.h"
#include "Graphics/Upscaling/UpscalingMath.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace
{
	constexpr float warmUp = 1.0f;
	// the profiler publishes every half second, the first values after the warm-up still contain it
	constexpr float publishTime = 0.5f;
	// a frame counts for at most this long. Starting an upscaler takes long frames which would use up warm-up and measurement
	constexpr float longestFrame = 0.1f;
}

UpscalerTestApplication::UpscalerTestApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine, const SampleArguments& arguments)
	:
	WorldGraphicsSampleApplication(width, height, name, commandLine),
	m_duration(arguments.testDuration),
	m_screenshotFolder(arguments.testScreenshotFolder)
{
	graphics.SetVSync(arguments.vsync);
	window.SetFullscreen(arguments.fullscreen);

	CreateCombinations();
}

void UpscalerTestApplication::OnLateUpdate(float deltaTime)
{
	WorldGraphicsSampleApplication::OnLateUpdate(deltaTime);

	// the interface would cost time and cover the pictures
	graphics.GetRenderer().GetImguiLayer().ToggleVisibility(false);

	if (m_current >= m_combinations.size())
		return;

	if (!m_isStarted)
	{
		Start();
		return;
	}

	m_time += (std::min)(deltaTime, longestFrame);

	if (m_time < warmUp)
		return;

	const bool isOver = m_time >= warmUp + m_duration;

	// at least one sample, also with a duration shorter than the publish time
	if (m_time >= warmUp + publishTime || isOver)
	{
		const GPUProfiler& gpu = graphics.GetProfiler().GetGPUProfiler();

		m_frameSum += gpu.GetTotal().average;

		for (const GPUProfiler::Step& step : gpu.GetSteps())
			if (graphics.IsUpscaled() && std::strcmp(step.name, "UpscalePass") == 0)
				m_upscaleSum += step.statistics.average;

		m_sampleCount++;
	}

	if (isOver)
		Finish();
}

void UpscalerTestApplication::CreateCombinations()
{
	const auto add = [this](std::string name, const UpscalerSettings& settings, std::optional<float> scalePosition = {})
		{
			m_combinations.push_back({ std::move(name), settings, scalePosition });
		};

	add("native", {});

	UpscalerSettings dlss;
	dlss.type = UpscalerType::DLSS;

	for (int quality = static_cast<int>(UpscalerQuality::NativeAA); quality < static_cast<int>(UpscalerQuality::Count); quality++)
		for (int preset = 0; preset < static_cast<int>(DlssPreset::Count); preset++)
		{
			UpscalerSettings settings = dlss;
			settings.quality = static_cast<UpscalerQuality>(quality);
			settings.dlss.presets.fill(static_cast<DlssPreset>(preset));

			add(std::string(GetName(settings.quality)) + " preset " + GetName(static_cast<DlssPreset>(preset)), settings);
		}

	dlss.quality = UpscalerQuality::Quality;

	add("render scale minimum", dlss, 0.0f);
	add("render scale half way", dlss, 0.5f);
	add("render scale maximum", dlss, 1.0f);

	for (const UpscalerExposure exposure : { UpscalerExposure::Automatic, UpscalerExposure::Scene })
	{
		UpscalerSettings settings = dlss;
		settings.exposure = exposure;

		add(std::string("exposure ") + GetName(exposure), settings);
	}

	add("off", {});

	dlss.quality = UpscalerQuality::Auto;
	add("on again", dlss);
}

// sets the settings of the current combination, or skips those which the machine can't do
void UpscalerTestApplication::Start()
{
	UpscalingSystem& upscaling = graphics.GetUpscaling();
	Combination& combination = m_combinations[m_current];
	UpscalerSettings& settings = combination.settings;

	if (settings.type != UpscalerType::None)
	{
		const UpscalerSupport support = upscaling.GetSupport(graphics, settings.type);

		if (support != UpscalerSupport::Supported)
		{
			Report("SKIP", std::string(GetName(settings.type)) + " can't be used: " + GetName(support));
			return;
		}
	}

	if (combination.scalePosition)
	{
		// the upscaler of the combination before answers
		const std::optional<UpscalerResolution> resolution = upscaling.GetResolution(settings.quality);

		if (!resolution)
		{
			Report("SKIP", std::string("no sizes of ") + GetName(settings.quality));
			return;
		}

		const float outputWidth = static_cast<float>(graphics.GetWidth());
		const float minimum = static_cast<float>(resolution->minimum.x) / outputWidth;
		const float maximum = static_cast<float>(resolution->maximum.x) / outputWidth;

		settings.renderScale = minimum + (maximum - minimum) * *combination.scalePosition;
	}

	upscaling.SetSettings(settings);

	m_isStarted = true;
	m_time = 0.0f;
	m_frameSum = 0.0;
	m_upscaleSum = 0.0;
	m_sampleCount = 0;
}

void UpscalerTestApplication::Finish()
{
	UpscalingSystem& upscaling = graphics.GetUpscaling();
	const Combination& combination = m_combinations[m_current];
	const UpscalerSettings& settings = combination.settings;

	const DirectX::XMUINT2 renderSize = { graphics.GetRenderWidth(), graphics.GetRenderHeight() };
	const DirectX::XMUINT2 outputSize = { graphics.GetWidth(), graphics.GetHeight() };
	const std::string& status = upscaling.GetStatusText();
	const bool shouldBeActive = settings.type != UpscalerType::None;

	std::vector<std::string> failures;

	const UpscalerQuality quality = UpscalingMath::ResolveQuality(settings.quality, outputSize.y);

	// the upscaler is there, but doesn't offer this quality
	if (shouldBeActive && !upscaling.GetActiveUpscaler() && !upscaling.GetResolution(settings.quality) && status.find("doesn't offer") != std::string::npos)
	{
		Report("SKIP", status);
		return;
	}

	if (!status.empty())
		failures.push_back("status: " + status);

	Upscaler* const upscaler = upscaling.GetActiveUpscaler();

	if (shouldBeActive != (upscaler != nullptr) || shouldBeActive != graphics.IsUpscaled())
		failures.push_back(shouldBeActive ? "it isn't active" : "it is still active");

	double memory = 0.0;

	if (upscaler != nullptr && shouldBeActive)
	{
		memory = static_cast<double>(upscaler->GetStatistics().gpuMemory) / (1024.0 * 1024.0);

		if (upscaler->GetType() != settings.type || upscaling.GetActiveQuality() != quality)
			failures.push_back("another upscaler or quality is active");

		if (m_upscaleSum == 0.0)
			failures.push_back("UpscalePass has no GPU time");

		const std::optional<UpscalerResolution> resolution = upscaling.GetResolution(settings.quality);

		if (!resolution)
			failures.push_back("no sizes of the quality");
		else
		{
			const DirectX::XMUINT2 expected = UpscalingMath::GetRenderSize(outputSize, *resolution, settings.renderScale);

			if (renderSize.x < resolution->minimum.x || renderSize.x > resolution->maximum.x || renderSize.y < resolution->minimum.y || renderSize.y > resolution->maximum.y)
				failures.push_back("the render size is out of its range");

			if (renderSize.x != expected.x || renderSize.y != expected.y)
				failures.push_back(std::format("the render size should be {} x {}", expected.x, expected.y));
		}

		if (quality == UpscalerQuality::NativeAA && settings.renderScale == 0.0f && (renderSize.x != outputSize.x || renderSize.y != outputSize.y))
			failures.push_back("NativeAA doesn't render at the output size");
	}
	else if (!shouldBeActive && (renderSize.x != outputSize.x || renderSize.y != outputSize.y))
		failures.push_back("the render size isn't the output size");

	const double samples = static_cast<double>(m_sampleCount);

	Report(failures.empty() ? "PASS" : "FAIL", std::format("{:4} x {:4} {:4} x {:4} {:9.2f} {:11.3f} {:9.1f}",
		renderSize.x, renderSize.y, outputSize.x, outputSize.y, m_frameSum / samples, m_upscaleSum / samples, memory), failures);

	if (!m_screenshotFolder.empty())
	{
		std::string file = std::format("{:02}-", m_current - 1) + combination.name + ".png";

		for (char& character : file)
			if (character == ' ')
				character = '-';

		// done at the end of this frame, the next combination starts after it
		graphics.RequestScreenshot(m_screenshotFolder / file);
	}
}

// prints the line of the current combination and goes to the next one
void UpscalerTestApplication::Report(const char* result, const std::string& details, const std::vector<std::string>& failures)
{
	if (m_current == 0)
		NetworkSampleConsole::Print(std::format("{:5} {:34} {:>11} {:>11} {:>9} {:>11} {:>9}", "", "combination", "render", "output", "frame ms", "upscale ms", "memory MB"));

	NetworkSampleConsole::Print(std::format("{:5} {:34} ", result, m_combinations[m_current].name) + details);

	for (const std::string& failure : failures)
		NetworkSampleConsole::Print("      " + failure);

	if (std::strcmp(result, "PASS") == 0)
		m_passed++;
	else if (std::strcmp(result, "FAIL") == 0)
		m_failed++;
	else
		m_skipped++;

	m_isStarted = false;
	m_current++;

	if (m_current < m_combinations.size())
		return;

	NetworkSampleConsole::Print(std::format("{}: {} passed, {} failed, {} skipped", m_failed == 0 ? "PASS" : "FAIL", m_passed, m_failed, m_skipped));
	RequestExit(m_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}
