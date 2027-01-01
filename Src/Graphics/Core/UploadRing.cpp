#include "UploadRing.h"

#include "Graphics.h"
#include "CommandList.h"
#include "Graphics/Resources/GraphicsBuffer.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

UploadRing::UploadRing() = default;
UploadRing::~UploadRing() = default;

void UploadRing::BeginFrame(Graphics& graphics)
{
	GetFrame(graphics).used = 0;
}

void UploadRing::Upload(Graphics& graphics, CommandList* commandList, const void* data, size_t size, GraphicsBuffer* destination, size_t destinationOffset)
{
	// keeps the source of the copy aligned
	const size_t offset = Reserve(graphics, size, 16);
	GraphicsBuffer* buffer = GetFrame(graphics).buffer.get();

	buffer->Update(graphics, data, size, offset);
	buffer->CopyPartiallyTo(graphics, commandList, offset, size, destination, destinationOffset);
}

void UploadRing::UploadTexture(Graphics& graphics, CommandList* commandList, const void* data, size_t rowSize, size_t rows, size_t dataRowPitch, ResourceFootprint footprint, GraphicsTexture* destination, unsigned int targetMip)
{
	const size_t offset = Reserve(graphics, footprint.totalBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
	GraphicsBuffer* buffer = GetFrame(graphics).buffer.get();

	buffer->Update(graphics, data, rowSize, rows, dataRowPitch, footprint.layout.Footprint.RowPitch, offset);
	footprint.layout.Offset = offset;

	commandList->SetResourceState(graphics, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commandList->SetResourceState(graphics, destination, D3D12_RESOURCE_STATE_COPY_DEST, targetMip);

	commandList->CopyBufferToTexture(graphics, destination->GetResource(), footprint, buffer->GetResource(), targetMip);

	commandList->SetResourceState(graphics, destination, destination->GetResourceTargetState(targetMip), targetMip);
	commandList->SetResourceState(graphics, buffer, buffer->GetResourceTargetState());
}

size_t UploadRing::Reserve(Graphics& graphics, size_t size, size_t alignment)
{
	THROW_INTERNAL_ERROR_IF("Upload was larger than the ring allows", size > maxUploadSize);

	Frame& frame = GetFrame(graphics);
	size_t offset = (frame.used + alignment - 1) / alignment * alignment;

	if (!frame.buffer || offset + size > frame.buffer->GetByteSize())
	{
		size_t capacity = maxUploadSize;

		if (frame.buffer)
		{
			capacity = 2 * frame.buffer->GetByteSize();

			// copies which were recorded before still read it
			graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(frame.buffer));
		}

		frame.buffer = std::make_unique<GraphicsBuffer>(graphics, static_cast<unsigned int>(capacity), 1, GraphicsResource::CPUAccess::write);
		offset = 0;
	}

	frame.used = offset + size;

	return offset;
}

UploadRing::Frame& UploadRing::GetFrame(Graphics& graphics)
{
	// uploads of the initialization come before the first frame
	if (m_frames.empty())
		m_frames.resize(graphics.GetBufferCount());

	return m_frames.at(graphics.GetCurrentBufferIndex());
}
