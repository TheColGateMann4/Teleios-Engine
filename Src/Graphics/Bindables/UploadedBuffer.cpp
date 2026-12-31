#include "UploadedBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/RootSignature.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cstring>

namespace
{
	// copying a few unchanged elements is cheaper than another copy
	constexpr unsigned int maxClosedGap = 16;
	constexpr size_t maxRanges = 64;
}

UploadedBuffer::UploadedBuffer(Graphics& graphics, TargetSlotAndShader target, unsigned int byteStride, unsigned int initialCapacity)
	:
	RootSignatureBindable({ target }),
	m_byteStride(byteStride),
	m_shaderState(target.target == ShaderVisibilityGraphic::PixelShader ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE :
		target.target == ShaderVisibilityGraphic::AllShaders ? D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
	m_uploadBuffers(graphics.GetBufferCount())
{
	m_buffer = std::make_unique<GraphicsBuffer>(graphics, initialCapacity, m_byteStride, GraphicsResource::CPUAccess::notavailable, m_shaderState);

	for (auto& uploadBuffer : m_uploadBuffers)
		uploadBuffer = std::make_unique<GraphicsBuffer>(graphics, initialCapacity, m_byteStride, GraphicsResource::CPUAccess::write);
}

void UploadedBuffer::AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams)
{
	for (const auto& target : GetTargets())
		rootSignatureParams->AddDescriptorParameter(this, target);
}

void UploadedBuffer::BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding)
{
	commandList->SetGraphicsDescriptor(graphics, this, *this, binding);
}

RootSignatureBindableType UploadedBuffer::GetRootSignatureBindableType() const
{
	return RootSignatureBindableType::rootSignature_BufferSRV;
}

D3D12_GPU_VIRTUAL_ADDRESS UploadedBuffer::GetGPUAddress(Graphics& graphics) const
{
	return m_buffer->GetGPUAddress();
}

bool UploadedBuffer::GrowBufferIfNeeded(Graphics& graphics, size_t neededCount)
{
	return GrowIfNeeded(graphics, m_buffer, neededCount, GraphicsResource::CPUAccess::notavailable, m_shaderState);
}

void UploadedBuffer::GrowUploadBufferIfNeeded(Graphics& graphics, size_t neededCount)
{
	// the fence of this frame has passed, so the GPU no longer reads its upload buffer
	GrowIfNeeded(graphics, m_uploadBuffers.at(graphics.GetCurrentBufferIndex()), neededCount, GraphicsResource::CPUAccess::write, D3D12_RESOURCE_STATE_COMMON);
}

GraphicsBuffer* UploadedBuffer::GetBuffer() const
{
	return m_buffer.get();
}

GraphicsBuffer* UploadedBuffer::GetUploadBuffer(Graphics& graphics) const
{
	return m_uploadBuffers.at(graphics.GetCurrentBufferIndex()).get();
}

void UploadedBuffer::UploadRanges(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, std::vector<ElementRange>& changed)
{
	if (changed.empty())
		return;

	const bool contentLost = GrowBufferIfNeeded(graphics, elementCount);
	GrowUploadBufferIfNeeded(graphics, elementCount);

	if (contentLost)
		changed.assign(1, { 0, static_cast<unsigned int>(elementCount) });
	else
	{
		std::ranges::sort(changed, {}, &ElementRange::begin);

		size_t last = 0;

		for (size_t i = 1; i < changed.size(); i++)
			if (changed[i].begin <= changed[last].end + maxClosedGap)
				changed[last].end = std::max(changed[last].end, changed[i].end);
			else
				changed[++last] = changed[i];

		changed.resize(last + 1);

		// too scattered, one large copy is better
		if (changed.size() > maxRanges)
			changed.assign(1, { changed.front().begin, changed.back().end });
	}

	THROW_INTERNAL_ERROR_IF("Changed range was out of bounds", changed.back().end > elementCount);

	GraphicsBuffer* buffer = GetBuffer();
	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);
	const size_t stride = m_byteStride;

	{
		char* pMappedData = static_cast<char*>(uploadBuffer->Map(graphics));

		for (const ElementRange& range : changed)
			std::memcpy(pMappedData + range.begin * stride, static_cast<const char*>(data) + range.begin * stride, (range.end - range.begin) * stride);

		uploadBuffer->UnMap(changed.front().begin * stride, changed.back().end * stride);
	}

	BEGIN_COMMAND_LIST_EVENT(commandList, "Copying changed ranges");

	commandList->SetResourceState(graphics, uploadBuffer, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commandList->SetResourceState(graphics, buffer, D3D12_RESOURCE_STATE_COPY_DEST);

	for (const ElementRange& range : changed)
		commandList->CopyBufferRegion(graphics, buffer->GetResource(), range.begin * stride, uploadBuffer->GetResource(), range.begin * stride, (range.end - range.begin) * stride);

	commandList->SetResourceState(graphics, buffer, buffer->GetResourceTargetState());
	commandList->SetResourceState(graphics, uploadBuffer, uploadBuffer->GetResourceTargetState());

	END_COMMAND_LIST_EVENT(commandList);
}

void UploadedBuffer::UploadRegion(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, size_t uploadOffset)
{
	// copies which were recorded before keep the old upload buffer alive
	GrowUploadBufferIfNeeded(graphics, uploadOffset + elementCount);

	GraphicsBuffer* buffer = GetBuffer();
	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);
	const size_t offset = uploadOffset * m_byteStride;
	const size_t size = elementCount * m_byteStride;

	{
		char* pMappedData = static_cast<char*>(uploadBuffer->Map(graphics));

		std::memcpy(pMappedData + offset, data, size);

		uploadBuffer->UnMap(offset, offset + size);
	}

	commandList->SetResourceState(graphics, uploadBuffer, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commandList->SetResourceState(graphics, buffer, D3D12_RESOURCE_STATE_COPY_DEST);

	commandList->CopyBufferRegion(graphics, buffer->GetResource(), 0, uploadBuffer->GetResource(), offset, size);

	commandList->SetResourceState(graphics, buffer, buffer->GetResourceTargetState());
	commandList->SetResourceState(graphics, uploadBuffer, uploadBuffer->GetResourceTargetState());
}

bool UploadedBuffer::GrowIfNeeded(Graphics& graphics, std::unique_ptr<GraphicsBuffer>& buffer, size_t neededCount, GraphicsResource::CPUAccess cpuAccess, D3D12_RESOURCE_STATES targetState)
{
	if (buffer->GetNumElements() >= neededCount)
		return false;

	const unsigned int newCount = static_cast<unsigned int>(std::max(neededCount, buffer->GetNumElements() * 2));

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(buffer));

	buffer = std::make_unique<GraphicsBuffer>(graphics, newCount, m_byteStride, cpuAccess, targetState);

	return true;
}
