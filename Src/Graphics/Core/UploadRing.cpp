#include "UploadRing.h"

#include "Graphics.h"
#include "Graphics/Resources/GraphicsBuffer.h"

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
	THROW_INTERNAL_ERROR_IF("Upload was larger than the ring allows", size > maxUploadSize);

	Frame& frame = GetFrame(graphics);

	if (!frame.buffer || frame.used + size > frame.buffer->GetByteSize())
	{
		size_t capacity = maxUploadSize;

		if (frame.buffer)
		{
			capacity = 2 * frame.buffer->GetByteSize();

			// copies which were recorded before still read it
			graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(frame.buffer));
		}

		frame.buffer = std::make_unique<GraphicsBuffer>(graphics, static_cast<unsigned int>(capacity), 1, GraphicsResource::CPUAccess::write);
		frame.used = 0;
	}

	frame.buffer->Update(graphics, data, size, frame.used);
	frame.buffer->CopyPartiallyTo(graphics, commandList, frame.used, size, destination, destinationOffset);

	// keeps the source of the next copy aligned
	frame.used += (size + 15) & ~static_cast<size_t>(15);
}

UploadRing::Frame& UploadRing::GetFrame(Graphics& graphics)
{
	// uploads of the initialization come before the first frame
	if (m_frames.empty())
		m_frames.resize(graphics.GetBufferCount());

	return m_frames.at(graphics.GetCurrentBufferIndex());
}
