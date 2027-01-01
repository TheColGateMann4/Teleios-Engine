#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Graphics/Resources/QueryHeap.h"
#include "Graphics/Resources/GraphicsBuffer.h"

#include "StepStatistics.h"

class Graphics;
class CommandList;

class GPUProfiler
{
public:
	static constexpr unsigned int maxSteps = 96; // the passes of the application are at most ApplicationPasses::maxPasses of them

	struct Step
	{
		const char* name = nullptr; // not copied, so it must have static lifetime
		float frameTime = 0.0f;
		StepStatistics statistics;
	};

public:
	void Initialize(Graphics& graphics);

public:
	void BeginFrame(Graphics& graphics, CommandList* commandList);
	// steps can't be nested, name must have static lifetime
	void BeginStep(Graphics& graphics, CommandList* commandList, const char* name);
	void EndStep(Graphics& graphics, CommandList* commandList);
	void EndFrame(Graphics& graphics, CommandList* commandList);

	void Publish();

public:
	const std::vector<Step>& GetSteps() const;
	const StepStatistics& GetTotal() const;

private:
	void ReadResults(Graphics& graphics, unsigned int bufferIndex);
	void RecordTimestamp(Graphics& graphics, CommandList* commandList, unsigned int entry);

private:
	// entries of one frame: frame start, frame end, then start and end of each step
	static constexpr unsigned int queriesPerFrame = 2 + 2 * maxSteps;

	struct FrameSlot
	{
		std::vector<const char*> stepNames;
		bool isPending = false;
	};

	std::unique_ptr<GraphicsBuffer> m_timestapReadbackBuffer;
	std::unique_ptr<QueryHeap> m_timestampHeap;
	std::vector<FrameSlot> m_slots;
	std::vector<Step> m_steps;
	StepStatistics m_total;
	UINT64 m_timestampFrequency = 0;
	unsigned int m_framesRead = 0;
	bool m_isStepOpen = false;
};
