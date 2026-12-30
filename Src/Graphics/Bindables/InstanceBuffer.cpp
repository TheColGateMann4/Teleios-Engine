#include "InstanceBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr unsigned int initialCapacity = 1024;
}

InstanceBuffer::InstanceBuffer(Graphics& graphics)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::VertexShader, 1 }, static_cast<unsigned int>(sizeof(unsigned int)), initialCapacity)
{

}

BindableType InstanceBuffer::GetBindableType() const
{
	return BindableType::bindable_instanceBuffer;
}

void InstanceBuffer::Begin(Graphics& graphics, size_t maxInstances)
{
	THROW_OBJECT_STATE_ERROR_IF("Instance buffer is already being written", m_pMappedData != nullptr);

	GrowBufferIfNeeded(graphics, maxInstances);
	GrowUploadBufferIfNeeded(graphics, maxInstances);

	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);

	m_pMappedData = static_cast<unsigned int*>(uploadBuffer->Map(graphics));
	m_mappedCapacity = std::min(GetBuffer()->GetNumElements(), uploadBuffer->GetNumElements());
	m_writtenCount = 0;
}

void InstanceBuffer::EnsureSpaceFor(size_t count) const
{
	THROW_INTERNAL_ERROR_IF("Instance buffer is too small", m_pMappedData == nullptr || m_writtenCount + count > m_mappedCapacity);
}

unsigned int InstanceBuffer::GetWrittenCount() const
{
	return m_writtenCount;
}

void InstanceBuffer::End(Graphics& graphics, CommandList* commandList)
{
	THROW_OBJECT_STATE_ERROR_IF("Instance buffer isn't being written", m_pMappedData == nullptr);

	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);
	const size_t writtenSize = m_writtenCount * sizeof(unsigned int);

	uploadBuffer->UnMap(0, writtenSize);
	m_pMappedData = nullptr;

	if (writtenSize > 0)
		uploadBuffer->CopyPartiallyTo(graphics, commandList, 0, writtenSize, GetBuffer(), 0);
}
