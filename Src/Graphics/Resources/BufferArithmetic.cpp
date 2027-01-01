#include "BufferArithmetic.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <limits>

size_t BufferArithmetic::GetGrownSize(size_t currentSize, size_t neededSize, size_t stride)
{
	THROW_INTERNAL_ERROR_IF("Stride of a buffer was 0", stride == 0);

	if (neededSize <= currentSize)
		return currentSize;

	// GraphicsBuffer and buffer views hold their size in 32 bits
	const size_t limit = (std::numeric_limits<unsigned int>::max)() / stride * stride;

	THROW_INTERNAL_ERROR_IF("A buffer would have to be larger than 4 GB, which is not supported", neededSize > limit);

	const size_t grown = currentSize + (std::min)(currentSize / 2, maxReserve);
	const size_t rounded = ((std::max)(neededSize, grown) + granularity - 1) / granularity * granularity;

	return (std::min)((rounded + stride - 1) / stride * stride, limit);
}

UploadPageLayout::Place UploadPageLayout::Add(size_t size)
{
	const size_t offset = (m_used + alignment - 1) / alignment * alignment;

	if (offset + size <= m_capacity)
	{
		m_used = offset + size;
		return { false, offset, m_capacity };
	}

	m_capacity = (std::max)(pageSize, size);
	m_used = size;

	return { true, 0, m_capacity };
}

void UploadPageLayout::Reset()
{
	m_used = 0;
	m_capacity = 0;
}
