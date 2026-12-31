#pragma once
#include "Includes/CppIncludes.h"

#include "UploadedBuffer.h"

// structured buffer of particle data (space 2), rewritten as a whole every time
class ParticleBuffer : public UploadedBuffer
{
public:
	ParticleBuffer(Graphics& graphics, unsigned int slot, unsigned int byteStride);

public:
	virtual BindableType GetBindableType() const override;

	// upload memory for 'count' elements, at least 1. Only write to it, then call Upload
	void* Map(Graphics& graphics, size_t count);

	// records the copy of what was mapped, has to be called before any draw of the frame
	void Upload(Graphics& graphics, CommandList* commandList);

private:
	unsigned int m_stride;
	size_t m_mappedCount = 0;
};
