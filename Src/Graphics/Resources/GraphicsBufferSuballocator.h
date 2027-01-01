#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Resources/GraphicsBuffer.h"
#include "Graphics/Resources/BufferArithmetic.h"

class BufferAllocatorUpdateListener
{
public:
	virtual ~BufferAllocatorUpdateListener() = default;

	virtual void UpdateCallback() = 0;
};

class GraphicsBufferSuballocator;

class BufferAllocatorChunk
{
public:
	BufferAllocatorChunk(size_t byteOffset_, size_t elementOffset_, size_t size_, unsigned int stride_, GraphicsBufferSuballocator* allocator_);
	~BufferAllocatorChunk();

	BufferAllocatorChunk(BufferAllocatorChunk&& other) noexcept;
	BufferAllocatorChunk& operator=(BufferAllocatorChunk&& other) noexcept;

	BufferAllocatorChunk(const BufferAllocatorChunk& other) = delete;
	BufferAllocatorChunk& operator=(const BufferAllocatorChunk& other) = delete;

public:
	size_t elementOffset;
	size_t byteOffset;
	size_t size;
	unsigned int stride;
	GraphicsBufferSuballocator* allocator;
};

enum class BufferType
{
	Static,
	Dynamic
};

class GraphicsBufferSuballocator
{
private:
	struct BufferChunkInfo
	{
		size_t offset;
		size_t size;
	};

	// freed, but the open command list may still read it. Later frames may fill it while earlier ones are in flight,
	// since the copies run on the same queue after them
	struct RetiredChunkInfo
	{
		BufferChunkInfo chunk;
		size_t fenceValue = 0;
		unsigned int frameIndex = 0;
		bool initialized = false;
	};

	// upload memory which is shared by the pushes
	struct UploadPage
	{
		std::unique_ptr<GraphicsBuffer> buffer;
		unsigned char* mapped = nullptr;
		size_t used = 0;
		size_t capacity = 0;

		// of the frame which copied from it last
		unsigned int frameIndex = 0;
		size_t fenceValue = 0;
	};

	// pages of the usual size which are kept, as creating one costs far more than filling it
	static constexpr size_t maxSparePages = 8;

	struct PendingCopy
	{
		size_t page;
		size_t sourceOffset;
		BufferChunkInfo target;
	};

public:
	GraphicsBufferSuballocator(Graphics& graphics, unsigned int numElements, unsigned int byteStride, D3D12_RESOURCE_STATES bufferState, BufferType type);

public:
	std::shared_ptr<BufferAllocatorChunk> Allocate(Graphics& graphics, size_t size, unsigned int stride);
	std::shared_ptr<BufferAllocatorChunk> Push(Graphics& graphics, void* data, size_t size, unsigned int stride);
	void Free(BufferAllocatorChunk* chunkInfo);
	void Write(Graphics& graphics, BufferAllocatorChunk* chunkInfo, void* data, size_t size, size_t offset);
	// without keepContent the content of a moved chunk is undefined, for chunks which are rewritten completely
	std::shared_ptr<BufferAllocatorChunk> Resize(Graphics& graphics, std::shared_ptr<BufferAllocatorChunk>& chunkInfo, size_t newSize, unsigned int stride, bool keepContent = true);

	// grows the buffer and records the copies of everything which was pushed. Data of a push is in the buffer only after it
	void Update(Graphics& graphics);

	GraphicsBuffer* GetResource() const;

	unsigned int GetByteStride() const;

	void RegisterForUpdates(BufferAllocatorUpdateListener* listener);
	void UnregisterFromUpdates(BufferAllocatorUpdateListener* listener);

private:
	std::optional<BufferChunkInfo> TryPushToFreeBlocks(Graphics& graphics, size_t size, unsigned int stride);
	BufferChunkInfo PushToEnd(size_t size, unsigned int stride);

	std::optional<std::vector<BufferChunkInfo>::iterator> GetBestMatchingChunk(size_t size, unsigned int stride);
	void RetireChunk(const BufferChunkInfo& chunkInfo);
	void ReclaimRetiredChunks(Graphics& graphics);
	void InsertFreeChunk(const BufferChunkInfo& chunkInfo);
	void ShrinkChunk(BufferAllocatorChunk* chunkInfo, size_t newSize);

	void Upload(Graphics& graphics, const void* data, const BufferChunkInfo& target);
	UploadPage TakePage(Graphics& graphics, size_t capacity);
	void Flush(Graphics& graphics);
	void Grow(Graphics& graphics, CommandList* commandList);
	void MoveContent(Graphics& graphics, const BufferChunkInfo& source, size_t targetOffset);

private:
	std::vector<BufferAllocatorUpdateListener*> m_updateListeners = {};
	std::unique_ptr<GraphicsBuffer> m_buffer;
	std::vector<BufferChunkInfo> m_freeChunks = {};
	std::vector<RetiredChunkInfo> m_retiredChunks = {};
	std::vector<BufferChunkInfo> m_usedChunks = {};
	std::vector<UploadPage> m_uploadPages = {};
	std::vector<UploadPage> m_sparePages = {};
	std::vector<PendingCopy> m_pendingCopies = {};
	UploadPageLayout m_pageLayout;
	size_t m_usedSpace = 0;
	unsigned int m_stride;
	BufferType m_type;
};