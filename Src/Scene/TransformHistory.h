#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include <span>

// CPU side of the transforms of the last frame, by scene index, for motion vectors.
// Takes no memory and no time until Reset. No GPU, so it is covered by tests
class TransformHistory
{
public:
	// before the transforms of a frame are written: what moved in the last frame has arrived
	void BeginFrame(const std::vector<DirectX::XMMATRIX>& transforms);

	// after they were written. Those of new and reused indices get no motion
	void EndFrame(const std::vector<DirectX::XMMATRIX>& transforms, std::span<const unsigned int> changedIndices);

	// no motion for anything, everything has to be uploaded. Starts the history
	void Reset(const std::vector<DirectX::XMMATRIX>& transforms);

	// stops the history and frees its memory
	void Clear();

	// the index is free, the mesh which gets it next didn't move
	void Release(unsigned int sceneIndex);

	// for what moves without its transform, such as a skin. Between BeginFrame and the next one
	void MarkMoved(unsigned int sceneIndex);

public:
	bool IsActive() const;

	const std::vector<DirectX::XMMATRIX>& GetPrevious() const;

	// indices whose previous transform changed in this frame. The uploader may reorder them
	std::vector<unsigned int>& GetUploads();

	// not 0 for scene indices which moved in this frame
	const std::vector<std::uint8_t>& GetMoved() const;

private:
	std::vector<DirectX::XMMATRIX> m_previous;
	std::vector<std::uint8_t> m_moved;
	std::vector<std::uint8_t> m_fresh; // released, so the previous transform belongs to another mesh
	std::vector<unsigned int> m_movedIndices; // of this frame
	std::vector<unsigned int> m_uploads;
	bool m_isActive = false;
};
