#pragma once
#include "Includes/CppIncludes.h"

#include "UploadedBuffer.h"

// structured buffer of light data read by shaders (space 1), particles are lit per vertex. Uploaded only when the content changed
class LightBuffer : public UploadedBuffer
{
public:
	LightBuffer(Graphics& graphics, unsigned int slot, unsigned int byteStride, unsigned int capacity);

public:
	virtual BindableType GetBindableType() const override;

	// records the copy, has to be called before any draw of the frame. 'data' holds elementCount elements, at most the capacity
	void Update(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount);

	// puts other content into the buffer for the draws which follow, for another camera. 'view' is from 0 on
	void Override(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, unsigned int view);

	// brings back what Update wrote
	void Restore(Graphics& graphics, CommandList* commandList);

private:
	std::vector<char> m_content; // what the buffer holds
	std::vector<ElementRange> m_changed; // kept to reuse the memory
	unsigned int m_stride;
	unsigned int m_capacity;
};
