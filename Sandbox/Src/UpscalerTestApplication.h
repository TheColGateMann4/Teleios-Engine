#pragma once
#include "WorldGraphicsSampleApplication.h"
#include "UpscalingArguments.h"

// goes through the upscaler settings on the scene of "-world-gfx", checks each combination and prints its times.
// "Sandbox.exe -upscaler-test". Ends with 0 when nothing failed, what the machine can't do is skipped
class UpscalerTestApplication : public WorldGraphicsSampleApplication
{
public:
	UpscalerTestApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine, const SampleArguments& arguments);

protected:
	virtual void OnLateUpdate(float deltaTime) override;

private:
	struct Combination
	{
		std::string name;
		UpscalerSettings settings;
		std::optional<float> scalePosition; // between the minimum (0) and maximum (1) render scale of the quality
	};

private:
	void CreateCombinations();
	void Start();
	void Finish();
	void Report(const char* result, const std::string& details, const std::vector<std::string>& failures = {});

private:
	std::vector<Combination> m_combinations;
	size_t m_current = 0;
	float m_duration = 0.0f; // of the measurement of each combination
	std::filesystem::path m_screenshotFolder;

	// of the current combination
	bool m_isStarted = false;
	float m_time = 0.0f;
	double m_frameSum = 0.0;
	double m_upscaleSum = 0.0;
	unsigned int m_sampleCount = 0;

	unsigned int m_passed = 0;
	unsigned int m_failed = 0;
	unsigned int m_skipped = 0;
};
