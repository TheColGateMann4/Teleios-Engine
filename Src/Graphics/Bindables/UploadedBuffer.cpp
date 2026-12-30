#include "UploadedBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/RootSignature.h"

#include <algorithm>

namespace
{
	constexpr D3D12_RESOURCE_STATES shaderState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
}

UploadedBuffer::UploadedBuffer(Graphics& graphics, unsigned int slot, unsigned int byteStride, unsigned int initialCapacity)
	:
	RootSignatureBindable({ { ShaderVisibilityGraphic::VertexShader, slot } }),
	m_byteStride(byteStride),
	m_uploadBuffers(graphics.GetBufferCount())
{
	m_buffer = std::make_unique<GraphicsBuffer>(graphics, initialCapacity, m_byteStride, GraphicsResource::CPUAccess::notavailable, shaderState);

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
	return GrowIfNeeded(graphics, m_buffer, neededCount, GraphicsResource::CPUAccess::notavailable, shaderState);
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

bool UploadedBuffer::GrowIfNeeded(Graphics& graphics, std::unique_ptr<GraphicsBuffer>& buffer, size_t neededCount, GraphicsResource::CPUAccess cpuAccess, D3D12_RESOURCE_STATES targetState)
{
	if (buffer->GetNumElements() >= neededCount)
		return false;

	const unsigned int newCount = static_cast<unsigned int>(std::max(neededCount, buffer->GetNumElements() * 2));

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(buffer));

	buffer = std::make_unique<GraphicsBuffer>(graphics, newCount, m_byteStride, cpuAccess, targetState);

	return true;
}
