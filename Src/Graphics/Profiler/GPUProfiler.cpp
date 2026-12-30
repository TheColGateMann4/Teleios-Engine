#include "GPUProfiler.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Resources/GraphicsBuffer.h"
#include "Graphics/Resources/QueryHeap.h"

#include "Macros/ErrorMacros.h"

#include <cstring>

void GPUProfiler::Initialize(Graphics& graphics)
{
	HRESULT hr;

	unsigned int bufferCount = graphics.GetBufferCount();

	m_timestampHeap = std::make_unique<QueryHeap>(graphics, queriesPerFrame * bufferCount);

	m_timestapReadbackBuffer = std::make_unique<GraphicsBuffer>(graphics, queriesPerFrame * bufferCount, sizeof(UINT64), GraphicsResource::CPUAccess::readwrite, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_NONE);

	m_slots.resize(bufferCount);

	THROW_ERROR(graphics.GetDeviceResources().GetCommandQueue()->GetTimestampFrequency(&m_timestampFrequency));
}

void GPUProfiler::BeginFrame(Graphics& graphics, CommandList* commandList)
{
	const unsigned int bufferIndex = graphics.GetCurrentBufferIndex();
	FrameSlot& slot = m_slots.at(bufferIndex);

	// the fence of this buffer was already waited for, so its queries are complete
	if (slot.isPending)
		ReadResults(graphics, bufferIndex);

	slot.stepNames.clear();
	slot.isPending = false;
	m_isStepOpen = false;

	RecordTimestamp(graphics, commandList, 0);
}

void GPUProfiler::BeginStep(Graphics& graphics, CommandList* commandList, const char* name)
{
	FrameSlot& slot = m_slots.at(graphics.GetCurrentBufferIndex());

	THROW_OBJECT_STATE_ERROR_IF("Tried to begin a GPU step while another one is open", m_isStepOpen);
	THROW_INTERNAL_ERROR_IF("Exceeded the maximum amount of GPU steps", slot.stepNames.size() >= maxSteps);

	const unsigned int stepIndex = static_cast<unsigned int>(slot.stepNames.size());

	slot.stepNames.push_back(name);
	m_isStepOpen = true;

	RecordTimestamp(graphics, commandList, 2 + 2 * stepIndex);
}

void GPUProfiler::EndStep(Graphics& graphics, CommandList* commandList)
{
	const FrameSlot& slot = m_slots.at(graphics.GetCurrentBufferIndex());

	THROW_OBJECT_STATE_ERROR_IF("Tried to end a GPU step while none is open", !m_isStepOpen);

	const unsigned int stepIndex = static_cast<unsigned int>(slot.stepNames.size()) - 1;

	m_isStepOpen = false;

	RecordTimestamp(graphics, commandList, 3 + 2 * stepIndex);
}

void GPUProfiler::EndFrame(Graphics& graphics, CommandList* commandList)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to end a GPU frame while a step is open", m_isStepOpen);

	const unsigned int bufferIndex = graphics.GetCurrentBufferIndex();
	FrameSlot& slot = m_slots.at(bufferIndex);

	RecordTimestamp(graphics, commandList, 1);

	commandList->ResolveQuery(
		graphics,
		m_timestampHeap.get(),
		D3D12_QUERY_TYPE_TIMESTAMP,
		queriesPerFrame * bufferIndex,
		2 + 2 * static_cast<unsigned int>(slot.stepNames.size()),
		m_timestapReadbackBuffer.get(),
		static_cast<unsigned int>(sizeof(UINT64)) * queriesPerFrame * bufferIndex
	);

	slot.isPending = true;
}

void GPUProfiler::Publish()
{
	for (Step& step : m_steps)
		step.statistics.Publish(m_framesRead);

	m_total.Publish(m_framesRead);

	m_framesRead = 0;
}

const std::vector<GPUProfiler::Step>& GPUProfiler::GetSteps() const
{
	return m_steps;
}

const StepStatistics& GPUProfiler::GetTotal() const
{
	return m_total;
}

void GPUProfiler::ReadResults(Graphics& graphics, unsigned int bufferIndex)
{
	const FrameSlot& slot = m_slots.at(bufferIndex);
	const unsigned int entryCount = 2 + 2 * static_cast<unsigned int>(slot.stepNames.size());

	std::array<UINT64, queriesPerFrame> timestamps = {};

	m_timestapReadbackBuffer->Read(graphics, timestamps.data(), static_cast<unsigned int>(sizeof(UINT64)) * entryCount, static_cast<unsigned int>(sizeof(UINT64)) * queriesPerFrame * bufferIndex);

	auto getTime = [&](unsigned int startEntry)
		{
			const UINT64 start = timestamps.at(startEntry);
			const UINT64 end = timestamps.at(startEntry + 1);

			if (end < start)
				return 0.0f;

			return static_cast<float>(static_cast<double>(end - start) * 1000.0 / static_cast<double>(m_timestampFrequency));
		};

	for (Step& step : m_steps)
		step.frameTime = 0.0f;

	for (unsigned int stepIndex = 0; stepIndex < slot.stepNames.size(); stepIndex++)
	{
		const char* name = slot.stepNames[stepIndex];

		size_t index = 0;

		for (; index < m_steps.size(); index++)
			if (std::strcmp(m_steps[index].name, name) == 0)
				break;

		if (index == m_steps.size())
		{
			Step step;
			step.name = name;

			m_steps.push_back(step);
		}

		m_steps[index].frameTime += getTime(2 + 2 * stepIndex);
	}

	for (Step& step : m_steps)
		step.statistics.Add(step.frameTime);

	m_total.Add(getTime(0));

	m_framesRead++;
}

void GPUProfiler::RecordTimestamp(Graphics& graphics, CommandList* commandList, unsigned int entry)
{
	commandList->Query(
		graphics,
		m_timestampHeap.get(),
		queriesPerFrame * graphics.GetCurrentBufferIndex() + entry,
		D3D12_QUERY_TYPE_TIMESTAMP
	);
}
