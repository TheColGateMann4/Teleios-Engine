#include "LightBuffer.h"

#include "Macros/ErrorMacros.h"

#include <cstring>

LightBuffer::LightBuffer(Graphics& graphics, unsigned int slot, unsigned int byteStride, unsigned int capacity)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::AllShaders, slot, 1 }, byteStride, capacity),
	m_stride(byteStride),
	m_capacity(capacity)
{

}

BindableType LightBuffer::GetBindableType() const
{
	return BindableType::bindable_lightBuffer;
}

void LightBuffer::Update(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount)
{
	THROW_INTERNAL_ERROR_IF("There were more lights than the light buffer has slots", elementCount > m_capacity);

	const size_t size = elementCount * m_stride;

	// shaders read only as many elements as SceneLighting counts, so there is nothing to clear
	if (size == 0 || (m_content.size() == size && std::memcmp(m_content.data(), data, size) == 0))
		return;

	m_content.assign(static_cast<const char*>(data), static_cast<const char*>(data) + size);

	m_changed.assign(1, { 0, static_cast<unsigned int>(elementCount) });
	UploadRanges(graphics, commandList, data, elementCount, m_changed);
}

void LightBuffer::Override(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, unsigned int view)
{
	THROW_INTERNAL_ERROR_IF("There were more lights than the light buffer has slots", elementCount > m_capacity);

	// the first place of the upload buffer is the one of Update
	if (elementCount != 0)
		UploadRegion(graphics, commandList, data, elementCount, static_cast<size_t>(view + 1) * m_capacity);
}

void LightBuffer::Restore(Graphics& graphics, CommandList* commandList)
{
	if (!m_content.empty())
		UploadRegion(graphics, commandList, m_content.data(), m_content.size() / m_stride, 0);
}
