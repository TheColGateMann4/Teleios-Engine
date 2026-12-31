#pragma once
#include "Includes/CppIncludes.h"

#include "Graphics/Core/Graphics.h"

// "-report <seconds>" of every sample: prints average and maximum of the frame, CPU work, GPU and their rows over that time, after a warm-up
class SampleReport
{
public:
	SampleReport(std::string_view commandLine);

public:
	// every frame, deltaTime in seconds. True once, when the time is over and the report can be printed
	bool Update(Graphics& graphics, float deltaTime);

	// 'details' of the sample go to the first line
	void Print(const std::string& details) const;

private:
	// collected from what the profiler publishes
	struct Row
	{
		const char* name = nullptr;
		bool isGpu = false;
		double sum = 0.0;
		float maximum = 0.0f;
		unsigned int samples = 0;
	};

	void AddRow(const char* name, bool isGpu, const StepStatistics& statistics);

private:
	float m_duration = 0.0f; // 0 without a report
	float m_time = 0.0f;
	double m_frameSum = 0.0;
	float m_frameMaximum = 0.0f;
	unsigned int m_frameCount = 0;
	unsigned int m_lateFrames = 0;
	std::vector<Row> m_rows;
};

// a sample which can print a report. GetReportDetails of the sample is added to it, if it has one
template<class Sample>
class ReportingSample : public Sample
{
public:
	template<class... Arguments>
	ReportingSample(std::string_view commandLine, Arguments&&... arguments)
		:
		Sample(std::forward<Arguments>(arguments)...),
		m_report(commandLine)
	{

	}

protected:
	virtual void OnLateUpdate(float deltaTime) override
	{
		Sample::OnLateUpdate(deltaTime);

		if (!m_report.Update(this->graphics, deltaTime))
			return;

		std::string details;

		if constexpr (requires(Sample& sample) { sample.GetReportDetails(); })
			details = this->GetReportDetails();

		m_report.Print(details);
	}

private:
	SampleReport m_report;
};
