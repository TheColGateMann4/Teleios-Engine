#include "ParticleBuffer.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"

#include "Macros/ErrorMacros.h"

namespace
{
	constexpr unsigned int initialCapacity = 256;
}

ParticleBuffer::ParticleBuffer(Graphics& graphics, unsigned int slot, unsigned int byteStride)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::AllShaders, slot, 2 }, byteStride, initialCapacity),
	m_stride(byteStride)
{

}

BindableType ParticleBuffer::GetBindableType() const
{
	return BindableType::bindable_particleBuffer;
}

void* ParticleBuffer::Map(Graphics& graphics, size_t count)
{
	THROW_OBJECT_STATE_ERROR_IF("Particle buffer is already mapped", m_mappedCount != 0);
	THROW_INTERNAL_ERROR_IF("Tried to map no elements of a particle buffer", count == 0);

	GrowBufferIfNeeded(graphics, count);
	GrowUploadBufferIfNeeded(graphics, count);

	m_mappedCount = count;

	return GetUploadBuffer(graphics)->Map(graphics);
}

void ParticleBuffer::Upload(Graphics& graphics, CommandList* commandList)
{
	THROW_OBJECT_STATE_ERROR_IF("Particle buffer isn't mapped", m_mappedCount == 0);

	GraphicsBuffer* uploadBuffer = GetUploadBuffer(graphics);
	const size_t size = m_mappedCount * m_stride;

	uploadBuffer->UnMap(0, size);
	uploadBuffer->CopyPartiallyTo(graphics, commandList, 0, size, GetBuffer(), 0);

	m_mappedCount = 0;
}
