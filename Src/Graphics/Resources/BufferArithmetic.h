#pragma once
#include "Includes/CppIncludes.h"

// arithmetic of the buffers which grow and of the upload pages which fill them, without the GPU

namespace BufferArithmetic
{
	// a committed buffer takes this much memory anyway
	constexpr size_t granularity = 64 * 1024;

	// the most a buffer grows by beyond what is needed
	constexpr size_t maxReserve = 64 * 1024 * 1024;

	// size of a buffer of elements of 'stride' bytes which holds 'neededSize' bytes. A buffer which has to grow gets
	// half of its size more, so that it isn't made again for every push. One which is made for a large push fits it.
	// Throws if that doesn't fit into a buffer
	size_t GetGrownSize(size_t currentSize, size_t neededSize, size_t stride);
}

// places data one after another into upload pages
class UploadPageLayout
{
public:
	static constexpr size_t pageSize = 1024 * 1024;
	static constexpr size_t alignment = 16;

	struct Place
	{
		bool needsNewPage;
		size_t offset;
		size_t capacity; // of the page
	};

public:
	Place Add(size_t size);

	// the next data starts a new page
	void Reset();

private:
	size_t m_used = 0;
	size_t m_capacity = 0;
};
