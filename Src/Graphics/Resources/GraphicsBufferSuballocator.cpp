#include "GraphicsBufferSuballocator.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/Fence.h"

BufferAllocatorChunk::BufferAllocatorChunk(size_t byteOffset_, size_t elementOffset_, size_t size_, unsigned int stride_, GraphicsBufferSuballocator* allocator_)
	:
	byteOffset(byteOffset_),
	elementOffset(elementOffset_),
	size(size_),
	stride(stride_),
	allocator(allocator_)
{

}

BufferAllocatorChunk::~BufferAllocatorChunk()
{
	if(allocator)
		allocator->Free(this);
}

BufferAllocatorChunk::BufferAllocatorChunk(BufferAllocatorChunk&& other) noexcept
	:
	byteOffset(other.byteOffset),
	elementOffset(other.elementOffset),
	size(other.size),
	allocator(other.allocator)
{
	other.byteOffset = 0;
	other.elementOffset = 0;
	other.size = 0;
	other.allocator = nullptr;
}

BufferAllocatorChunk& BufferAllocatorChunk::operator=(BufferAllocatorChunk&& other) noexcept
{
	byteOffset = other.byteOffset;
	elementOffset = other.elementOffset;
	size = other.size;
	allocator = other.allocator;

	other.byteOffset = 0;
	other.elementOffset = 0;
	other.size = 0;
	other.allocator = nullptr;

	return *this;
}

GraphicsBufferSuballocator::GraphicsBufferSuballocator(Graphics& graphics, unsigned int numElements, unsigned int byteStride, D3D12_RESOURCE_STATES bufferState, BufferType type)
	:
	m_stride(byteStride),
	m_type(type)
{
	if (numElements == 0)
		return;

	GraphicsResource::CPUAccess cpuAccess = m_type == BufferType::Static ? GraphicsResource::CPUAccess::notavailable : GraphicsResource::CPUAccess::readwrite;

	m_buffer = std::make_unique<GraphicsBuffer>(graphics, numElements, byteStride, cpuAccess, bufferState);
}

std::shared_ptr<BufferAllocatorChunk> GraphicsBufferSuballocator::Allocate(Graphics& graphics, size_t size, unsigned int stride)
{
	auto optPushed = TryPushToFreeBlocks(graphics, size, stride);

	BufferChunkInfo chunk = optPushed ? *optPushed : PushToEnd(size, stride);

	m_usedChunks.push_back(chunk);

	return std::make_shared<BufferAllocatorChunk>(chunk.offset, chunk.offset / stride, chunk.size, stride, this);
}

std::shared_ptr<BufferAllocatorChunk> GraphicsBufferSuballocator::Push(Graphics& graphics, void* data, size_t size, unsigned int stride)
{
	auto optPushed = TryPushToFreeBlocks(graphics, size, stride);

	BufferChunkInfo chunk = optPushed ? *optPushed : PushToEnd(size, stride);

	m_usedChunks.push_back(chunk);

	Upload(graphics, data, chunk);

	return std::make_shared<BufferAllocatorChunk>(chunk.offset, chunk.offset / stride, chunk.size, stride, this);
}

void GraphicsBufferSuballocator::Free(BufferAllocatorChunk* chunkInfo)
{
	THROW_INTERNAL_ERROR_IF("Passed graphics buffers allocator was NULL", chunkInfo == nullptr);
	THROW_INTERNAL_ERROR_IF("Tried to use chunk from different graphics buffer allocator", chunkInfo->allocator != this);

	// erasing free chunk
	{
		auto found = std::find_if(m_usedChunks.begin(), m_usedChunks.end(),
			[chunkInfo](const BufferChunkInfo& c)
			{
				return c.offset == chunkInfo->byteOffset && c.size == chunkInfo->size;
			}
		);

		THROW_INTERNAL_ERROR_IF("Could not find chunk to free", found == m_usedChunks.end());

		m_usedChunks.erase(found);
	}

	RetireChunk(BufferChunkInfo(chunkInfo->byteOffset, chunkInfo->size));
}

void GraphicsBufferSuballocator::Write(Graphics& graphics, BufferAllocatorChunk* chunkInfo, void* data, size_t size, size_t offset)
{
	THROW_INTERNAL_ERROR_IF("Tried to access memory out of chunk bounds", size > chunkInfo->size);

	const size_t start = chunkInfo->byteOffset + offset;

	// what was pushed here before has to be copied first, and the buffer has to reach this far
	const bool isPending = std::ranges::any_of(m_pendingCopies, [start, size](const PendingCopy& copy)
		{
			return start < copy.target.offset + copy.target.size && copy.target.offset < start + size;
		});

	if (isPending || !m_buffer || start + size > m_buffer->GetByteSize())
		Flush(graphics);

	THROW_INTERNAL_ERROR_IF("Tried to access memory out of resource bounds", start + size > m_buffer->GetByteSize());

	m_buffer->Update(graphics, data, size, start);
}

std::shared_ptr<BufferAllocatorChunk> GraphicsBufferSuballocator::Resize(Graphics& graphics, std::shared_ptr<BufferAllocatorChunk>& chunkInfo, size_t newSize, unsigned int stride, bool keepContent)
{
	// return the same size
	if (chunkInfo->size == newSize)
		return chunkInfo;

	// shrink
	if (chunkInfo->size > newSize)
	{
		ShrinkChunk(chunkInfo.get(), newSize);
		return chunkInfo;
	}

	// grow
	{
		// the old chunk is retired and can't be handed out yet, so the new one is somewhere else
		std::shared_ptr<BufferAllocatorChunk> result = Allocate(graphics, newSize, stride);

		// recorded right away, so that later writes to the new chunk aren't overwritten by old content
		if (keepContent)
		{
			Flush(graphics);
			MoveContent(graphics, BufferChunkInfo(chunkInfo->byteOffset, chunkInfo->size), result->byteOffset);
		}

		Free(chunkInfo.get());
		chunkInfo->allocator = nullptr;

		return result;
	}
}

void GraphicsBufferSuballocator::Update(Graphics& graphics)
{
	for (auto& retired : m_retiredChunks)
	{
		if (retired.initialized)
			continue;

		retired.frameIndex = graphics.GetCurrentBufferIndex();
		retired.fenceValue = graphics.GetFence(retired.frameIndex)->GetValue();
		retired.initialized = true;
	}

	ReclaimRetiredChunks(graphics);
	Flush(graphics);
}

void GraphicsBufferSuballocator::Upload(Graphics& graphics, const void* data, const BufferChunkInfo& target)
{
	const UploadPageLayout::Place place = m_pageLayout.Add(target.size);

	if (place.needsNewPage)
		m_uploadPages.push_back(TakePage(graphics, place.capacity));

	UploadPage& page = m_uploadPages.back();

	std::memcpy(page.mapped + place.offset, data, target.size);
	page.used = place.offset + target.size;

	m_pendingCopies.push_back({ m_uploadPages.size() - 1, place.offset, target });
}

GraphicsBufferSuballocator::UploadPage GraphicsBufferSuballocator::TakePage(Graphics& graphics, size_t capacity)
{
	// one which the GPU is done with
	const auto spare = std::ranges::find_if(m_sparePages, [&graphics, capacity](const UploadPage& page)
		{
			return page.capacity == capacity && graphics.GetFence(page.frameIndex)->Get()->GetCompletedValue() > page.fenceValue;
		});

	if (spare != m_sparePages.end())
	{
		UploadPage page = std::move(*spare);
		m_sparePages.erase(spare);

		return page;
	}

	UploadPage page;
	page.capacity = capacity;
	page.buffer = std::make_unique<GraphicsBuffer>(graphics, static_cast<unsigned int>(capacity), 1, GraphicsResource::CPUAccess::write);
	page.mapped = static_cast<unsigned char*>(page.buffer->Map(graphics)); // stays mapped

	return page;
}

// everything is recorded right away and in this order: the content of the old buffer, then the pushes
void GraphicsBufferSuballocator::Flush(Graphics& graphics)
{
	const bool isGrowing = !m_buffer || m_usedSpace > m_buffer->GetByteSize();

	if (m_usedSpace == 0 || !isGrowing && m_pendingCopies.empty())
		return;

	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	if (isGrowing)
		Grow(graphics, commandList);

	if (m_pendingCopies.empty())
		return;

	commandList->SetResourceState(graphics, m_buffer.get(), D3D12_RESOURCE_STATE_COPY_DEST);

	auto copy = m_pendingCopies.begin();

	// the copies are in the order of their pages
	for (size_t i = 0; i < m_uploadPages.size(); i++)
	{
		UploadPage& page = m_uploadPages[i];

		commandList->SetResourceState(graphics, page.buffer.get(), D3D12_RESOURCE_STATE_COPY_SOURCE);

		for (; copy != m_pendingCopies.end() && copy->page == i; ++copy)
			commandList->CopyBufferRegion(graphics, m_buffer->GetResource(), copy->target.offset, page.buffer->GetResource(), copy->sourceOffset, copy->target.size);

		commandList->SetResourceState(graphics, page.buffer.get(), page.buffer->GetResourceTargetState());

		if (page.capacity == UploadPageLayout::pageSize && m_sparePages.size() < maxSparePages)
		{
			page.frameIndex = graphics.GetCurrentBufferIndex();
			page.fenceValue = graphics.GetFence(page.frameIndex)->GetValue();
			page.used = 0;

			m_sparePages.push_back(std::move(page));
		}
		else
			graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(page.buffer));
	}

	commandList->SetResourceState(graphics, m_buffer.get(), m_buffer->GetResourceTargetState());

	m_uploadPages.clear();
	m_pendingCopies.clear();
	m_pageLayout.Reset();
}

void GraphicsBufferSuballocator::Grow(Graphics& graphics, CommandList* commandList)
{
	const size_t byteSize = BufferArithmetic::GetGrownSize(m_buffer ? m_buffer->GetByteSize() : 0, m_usedSpace, m_stride);
	const unsigned int numElements = static_cast<unsigned int>(byteSize / m_stride);

	std::unique_ptr<GraphicsBuffer> newBuffer = std::make_unique<GraphicsBuffer>(graphics, numElements, m_stride, GraphicsResource::CPUAccess::notavailable);

	if (m_buffer)
	{
		m_buffer->CopyPartiallyTo(graphics, commandList, 0, m_buffer->GetByteSize(), newBuffer.get(), 0);

		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(m_buffer));
	}

	m_buffer = std::move(newBuffer);

	for (auto* updateListener : m_updateListeners)
		updateListener->UpdateCallback();
}

// a resource can't be source and destination of a copy at once, so the content goes through a buffer in between
void GraphicsBufferSuballocator::MoveContent(Graphics& graphics, const BufferChunkInfo& source, size_t targetOffset)
{
	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	auto intermediate = std::make_unique<GraphicsBuffer>(graphics, static_cast<unsigned int>(source.size), 1, GraphicsResource::CPUAccess::notavailable);

	m_buffer->CopyPartiallyTo(graphics, commandList, source.offset, source.size, intermediate.get(), 0);
	intermediate->CopyPartiallyTo(graphics, commandList, 0, source.size, m_buffer.get(), targetOffset);

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(intermediate));
}

GraphicsBuffer* GraphicsBufferSuballocator::GetResource() const
{
	return m_buffer.get();
}

unsigned int GraphicsBufferSuballocator::GetByteStride() const
{
	return m_stride;
}

void GraphicsBufferSuballocator::RegisterForUpdates(BufferAllocatorUpdateListener* listener)
{
	m_updateListeners.push_back(listener);
}

void GraphicsBufferSuballocator::UnregisterFromUpdates(BufferAllocatorUpdateListener* listener)
{
	std::erase(m_updateListeners, listener);
}


UINT64 GetAligned(UINT64 value, UINT stride)
{
	return ((value + stride - 1) / stride) * stride;
}

std::optional<GraphicsBufferSuballocator::BufferChunkInfo> GraphicsBufferSuballocator::TryPushToFreeBlocks(Graphics& graphics, size_t size, unsigned int stride)
{
	auto found = GetBestMatchingChunk(size, stride);

	if (!found)
		return std::nullopt;

	const BufferChunkInfo foundChunk = **found;

	BufferChunkInfo result = foundChunk;
	result.offset = GetAligned(result.offset, stride);
	result.size = size;

	BufferChunkInfo remainingBefore = foundChunk;
	remainingBefore.size = result.offset - remainingBefore.offset;

	BufferChunkInfo remainingAfter = foundChunk;
	remainingAfter.offset = result.offset + size;
	remainingAfter.size -= remainingBefore.size + size;

	m_freeChunks.erase(*found);

	if (result.offset != remainingBefore.offset)
		InsertFreeChunk(remainingBefore);

	if (remainingAfter.size != 0)
		InsertFreeChunk(remainingAfter);

	return result;
}

GraphicsBufferSuballocator::BufferChunkInfo GraphicsBufferSuballocator::PushToEnd(size_t size, unsigned int stride)
{
	size_t offset = GetAligned(m_usedSpace, stride);

	// nothing ever used the gap
	if (offset != m_usedSpace)
		InsertFreeChunk(BufferChunkInfo(m_usedSpace, offset - m_usedSpace));

	m_usedSpace = offset + size;
	return BufferChunkInfo( offset, size);
}

std::optional<std::vector<GraphicsBufferSuballocator::BufferChunkInfo>::iterator> GraphicsBufferSuballocator::GetBestMatchingChunk(size_t size, unsigned int stride)
{
	auto found = m_freeChunks.end();

	for (auto it = m_freeChunks.begin(); it != m_freeChunks.end(); ++it)
	{
		size_t alignedOffset = GetAligned(it->offset, stride);

		if (alignedOffset - it->offset >= it->size)
			continue;

		size_t foundSize = it->size - (alignedOffset - it->offset);

		if (foundSize < size)
			continue;

		if (found == m_freeChunks.end() || foundSize < found->size)
			found = it;
	}

	if (found != m_freeChunks.end())
		return found;

	return std::nullopt;
}

void GraphicsBufferSuballocator::RetireChunk(const BufferChunkInfo& chunkInfo)
{
	m_retiredChunks.push_back(RetiredChunkInfo(chunkInfo));
}

// chunks join the free ones only here, so that what was freed last can't be handed out with an older neighbor
void GraphicsBufferSuballocator::ReclaimRetiredChunks(Graphics& graphics)
{
	std::erase_if(m_retiredChunks, [this, &graphics](const RetiredChunkInfo& retired)
		{
			if (!retired.initialized || graphics.GetFence(retired.frameIndex)->GetValue() <= retired.fenceValue)
				return false;

			InsertFreeChunk(retired.chunk);
			return true;
		});
}

void GraphicsBufferSuballocator::InsertFreeChunk(const BufferChunkInfo& chunkInfo)
{
	BufferChunkInfo chunk = chunkInfo;

	auto it = std::lower_bound(m_freeChunks.begin(), m_freeChunks.end(), chunk,
		[](const BufferChunkInfo& a, const BufferChunkInfo& b)
		{
			return a.offset < b.offset;
		});

	// try merge with next entry
	if (it != m_freeChunks.end())
	{
		if (chunk.offset + chunk.size == it->offset)
		{
			chunk.size += it->size;
			it = m_freeChunks.erase(it);
		}
	}

	// try merge with previous one
	if (it != m_freeChunks.begin() &&
		std::prev(it)->offset + std::prev(it)->size == chunk.offset)
	{
		std::prev(it)->size += chunk.size;
	}
	else
	{
		m_freeChunks.insert(it, chunk);
	}
}

void GraphicsBufferSuballocator::ShrinkChunk(BufferAllocatorChunk* chunkInfo, size_t newSize)
{
	auto found = std::find_if(m_usedChunks.begin(), m_usedChunks.end(),
		[chunkInfo](const BufferChunkInfo& c)
		{
			return c.offset == chunkInfo->byteOffset && c.size == chunkInfo->size;
		}
	);

	THROW_INTERNAL_ERROR_IF("Could not find chunk to free", found == m_usedChunks.end());

	found->size = newSize;

	RetireChunk(BufferChunkInfo(chunkInfo->byteOffset + newSize, chunkInfo->size - newSize));

	chunkInfo->size = newSize;
}