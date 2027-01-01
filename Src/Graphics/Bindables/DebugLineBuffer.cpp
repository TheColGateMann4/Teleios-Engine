#include "DebugLineBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Core/FrameResourceDeleter.h"
#include "Scene/DebugDraw.h"

#include <algorithm>
#include <cstring>

namespace
{
	constexpr size_t initialCapacity = 1024;
}

DebugLineBuffer::DebugLineBuffer(Graphics& graphics)
	:
	RootSignatureBindable({ { ShaderVisibilityGraphic::VertexShader, 0 } }),
	m_buffers(graphics.GetBufferCount())
{
	// the root signature and the first bind need an address
	for (auto& buffer : m_buffers)
		buffer = std::make_unique<GraphicsBuffer>(graphics, static_cast<unsigned int>(initialCapacity), static_cast<unsigned int>(sizeof(DebugVertex)), GraphicsResource::CPUAccess::write);
}

void DebugLineBuffer::AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams)
{
	for (const auto& target : GetTargets())
		rootSignatureParams->AddDescriptorParameter(this, target);
}

void DebugLineBuffer::BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding)
{
	commandList->SetGraphicsDescriptor(graphics, this, *this, binding);
}

BindableType DebugLineBuffer::GetBindableType() const
{
	return BindableType::bindable_debugLineBuffer;
}

RootSignatureBindableType DebugLineBuffer::GetRootSignatureBindableType() const
{
	return RootSignatureBindableType::rootSignature_BufferSRV;
}

D3D12_GPU_VIRTUAL_ADDRESS DebugLineBuffer::GetGPUAddress(Graphics& graphics) const
{
	return m_buffers.at(m_currentIndex)->GetGPUAddress();
}

void DebugLineBuffer::Upload(Graphics& graphics, std::span<const DebugVertex> first, std::span<const DebugVertex> second)
{
	m_currentIndex = graphics.GetCurrentBufferIndex();

	std::unique_ptr<GraphicsBuffer>& buffer = m_buffers.at(m_currentIndex);
	const size_t count = first.size() + second.size();

	if (count > buffer->GetNumElements())
	{
		const unsigned int capacity = static_cast<unsigned int>((std::max)(count, buffer->GetNumElements() * 2));

		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(buffer));

		buffer = std::make_unique<GraphicsBuffer>(graphics, capacity, static_cast<unsigned int>(sizeof(DebugVertex)), GraphicsResource::CPUAccess::write);
	}

	// the fence of this frame has passed, so the GPU no longer reads its buffer
	DebugVertex* mapped = static_cast<DebugVertex*>(buffer->Map(graphics));

	if (!first.empty())
		std::memcpy(mapped, first.data(), first.size_bytes());

	if (!second.empty())
		std::memcpy(mapped + first.size(), second.data(), second.size_bytes());

	buffer->UnMap(0, count * sizeof(DebugVertex));
}
