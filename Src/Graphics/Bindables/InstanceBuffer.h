#pragma once
#include "Includes/CppIncludes.h"

#include "UploadedBuffer.h"

class Graphics;
class CommandList;

// scene indices of the visible instances of all passes and views of a frame, one after another
class InstanceBuffer : public UploadedBuffer
{
public:
	InstanceBuffer(Graphics& graphics);

public:
	virtual BindableType GetBindableType() const override;

public: // writing, once per frame
	// the address can only change here, so it has to be called before any draw of the frame
	void Begin(Graphics& graphics, size_t maxInstances);

	// call before pushing up to count indices
	void EnsureSpaceFor(size_t count) const;

	// writes to write-combined memory, which should never be read back
	void Push(unsigned int sceneIndex)
	{
		m_pMappedData[m_writtenCount++] = sceneIndex;
	}

	unsigned int GetWrittenCount() const;

	// records the copy to the buffer used by shaders
	void End(Graphics& graphics, CommandList* commandList);

private:
	unsigned int* m_pMappedData = nullptr;
	unsigned int m_writtenCount = 0;
	size_t m_mappedCapacity = 0;
};
