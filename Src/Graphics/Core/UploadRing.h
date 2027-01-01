#pragma once
#include "Includes/CppIncludes.h"

class Graphics;
class CommandList;
class GraphicsBuffer;
class GraphicsTexture;
struct ResourceFootprint;

// upload memory for small updates of buffers and textures which the CPU can't write, one buffer for each frame in
// flight. Creating a resource for each update costs far more than the copy
class UploadRing
{
public:
	UploadRing();
	~UploadRing();

public:
	// larger uploads should use a resource of their own, so the buffers stay small
	static constexpr size_t maxUploadSize = 64 * 1024;

	// once the fence of the current frame has passed, so the GPU no longer reads its buffer
	void BeginFrame(Graphics& graphics);

	// records a copy of the data into 'destination' on the open command list
	void Upload(Graphics& graphics, CommandList* commandList, const void* data, size_t size, GraphicsBuffer* destination, size_t destinationOffset);

	// the same for one mip of a texture. 'footprint' is the one of the mip, whose size is the limit above
	void UploadTexture(Graphics& graphics, CommandList* commandList, const void* data, size_t rowSize, size_t rows, size_t dataRowPitch, ResourceFootprint footprint, GraphicsTexture* destination, unsigned int targetMip);

private:
	struct Frame
	{
		std::unique_ptr<GraphicsBuffer> buffer;
		size_t used = 0;
	};

private:
	Frame& GetFrame(Graphics& graphics);

	// offset of free space in the buffer of the current frame
	size_t Reserve(Graphics& graphics, size_t size, size_t alignment);

private:
	std::vector<Frame> m_frames;
};
