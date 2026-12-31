#pragma once
#include "Includes/CppIncludes.h"

#include "Bindable.h"
#include "Graphics/Resources/GraphicsBuffer.h"
#include "Scene/RangeAllocator.h" // ElementRange

class Graphics;
class CommandList;

// buffer read by shaders as a root SRV, written through one upload buffer for each frame in flight
class UploadedBuffer : public Bindable, public RootSignatureBindable
{
public:
	virtual void AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams) override;

	virtual void BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding) override;

	virtual RootSignatureBindableType GetRootSignatureBindableType() const override;

	virtual D3D12_GPU_VIRTUAL_ADDRESS GetGPUAddress(Graphics& graphics) const override;

protected:
	UploadedBuffer(Graphics& graphics, TargetSlotAndShader target, unsigned int byteStride, unsigned int initialCapacity);

	// the address changes here, so it has to be called before any draw of the frame. True if the content was lost
	bool GrowBufferIfNeeded(Graphics& graphics, size_t neededCount);

	// for the upload buffer of the current frame
	void GrowUploadBufferIfNeeded(Graphics& graphics, size_t neededCount);

	GraphicsBuffer* GetBuffer() const;
	GraphicsBuffer* GetUploadBuffer(Graphics& graphics) const; // of the current frame

	// records the copies of the changed ranges of the data, or of all of it if the buffer had to grow.
	// Has to be called before any draw of the frame. 'changed' gets reordered and merged
	void UploadRanges(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, std::vector<ElementRange>& changed);

	// copies the elements to the start of the buffer, through their own place in the upload buffer of the frame.
	// For content which changes between draws of one frame
	void UploadRegion(Graphics& graphics, CommandList* commandList, const void* data, size_t elementCount, size_t uploadOffset);

private:
	bool GrowIfNeeded(Graphics& graphics, std::unique_ptr<GraphicsBuffer>& buffer, size_t neededCount, GraphicsResource::CPUAccess cpuAccess, D3D12_RESOURCE_STATES targetState);

private:
	unsigned int m_byteStride;
	D3D12_RESOURCE_STATES m_shaderState; // of the buffer, by the stage which reads it
	std::unique_ptr<GraphicsBuffer> m_buffer;
	std::vector<std::unique_ptr<GraphicsBuffer>> m_uploadBuffers; // one for each frame in flight
};
