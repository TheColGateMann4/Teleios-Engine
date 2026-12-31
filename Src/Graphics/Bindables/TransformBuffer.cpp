#include "TransformBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"

#include "Scene/SceneLimits.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cstring>

namespace
{
	// copying a few unchanged elements is cheaper than another copy
	constexpr unsigned int maxClosedGap = 16;
	constexpr size_t maxRanges = 64;

	constexpr unsigned int stride = static_cast<unsigned int>(sizeof(DirectX::XMMATRIX));
}

TransformBuffer::TransformBuffer(Graphics& graphics, unsigned int slot)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::VertexShader, slot }, stride, SceneLimits::initialTransformCapacity)
{

}

BindableType TransformBuffer::GetBindableType() const
{
	return BindableType::bindable_transformBuffer;
}

void TransformBuffer::Update(Graphics& graphics, CommandList* commandList, const std::vector<DirectX::XMMATRIX>& transforms, std::vector<unsigned int>& changedIndices)
{
	if (changedIndices.empty())
		return;

	const bool contentLost = GrowBufferIfNeeded(graphics, transforms.size());
	GrowUploadBufferIfNeeded(graphics, transforms.size());

	if (contentLost)
		m_ranges.assign(1, { 0, static_cast<unsigned int>(transforms.size()) });
	else
		BuildRanges(changedIndices, transforms.size());

	THROW_INTERNAL_ERROR_IF("Changed transform index was out of range", m_ranges.back().end > transforms.size());

	GraphicsBuffer* buffer = GetBuffer();
	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);

	{
		DirectX::XMMATRIX* pMappedData = static_cast<DirectX::XMMATRIX*>(uploadBuffer->Map(graphics));

		for (const Range& range : m_ranges)
			std::memcpy(pMappedData + range.begin, transforms.data() + range.begin, static_cast<size_t>(range.end - range.begin) * stride);

		uploadBuffer->UnMap(static_cast<size_t>(m_ranges.front().begin) * stride, static_cast<size_t>(m_ranges.back().end) * stride);
	}

	BEGIN_COMMAND_LIST_EVENT(commandList, "Copying changed transforms");

	commandList->SetResourceState(graphics, uploadBuffer, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commandList->SetResourceState(graphics, buffer, D3D12_RESOURCE_STATE_COPY_DEST);

	for (const Range& range : m_ranges)
	{
		const size_t offset = static_cast<size_t>(range.begin) * stride;
		const size_t size = static_cast<size_t>(range.end - range.begin) * stride;

		commandList->CopyBufferRegion(graphics, buffer->GetResource(), offset, uploadBuffer->GetResource(), offset, size);
	}

	commandList->SetResourceState(graphics, buffer, buffer->GetResourceTargetState());
	commandList->SetResourceState(graphics, uploadBuffer, uploadBuffer->GetResourceTargetState());

	END_COMMAND_LIST_EVENT(commandList);
}

void TransformBuffer::BuildRanges(std::vector<unsigned int>& changedIndices, size_t transformCount)
{
	m_ranges.clear();

	// with an eighth or more changed, sorting costs more than copying what lies between
	if (changedIndices.size() * 8 >= transformCount)
	{
		const auto [first, last] = std::ranges::minmax(changedIndices);

		m_ranges.push_back({ first, last + 1 });
		return;
	}

	std::ranges::sort(changedIndices);

	for (const unsigned int index : changedIndices)
	{
		if (!m_ranges.empty() && index <= m_ranges.back().end + maxClosedGap)
			m_ranges.back().end = index + 1;
		else
			m_ranges.push_back({ index, index + 1 });
	}

	// too scattered, one large copy is better
	if (m_ranges.size() > maxRanges)
		m_ranges.assign(1, { changedIndices.front(), changedIndices.back() + 1 });
}
