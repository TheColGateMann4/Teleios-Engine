#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "RangeAllocator.h"

#include <span>

// CPU side of the buffers which vertex shaders skin with: the matrices of all skins and the first one for each scene index.
// Collects what has to be uploaded. No GPU, so it is covered by tests
class SkinMatrixStorage
{
public:
	// gives the skin of the scene index its range and copies the matrices if the revision or the count differs.
	// Without matrices the range is filled with identities. True if matrices changed
	bool Set(unsigned int sceneIndex, std::span<const DirectX::XMMATRIX> matrices, size_t matrixCount, std::uint64_t revision);

	// frees the range of the scene index, if it has one
	void Release(unsigned int sceneIndex);

public:
	// all ranges and what is unused between them
	const std::vector<DirectX::XMMATRIX>& GetMatrices() const;

	// first matrix of each scene index, meaningless for indices without a skin
	const std::vector<unsigned int>& GetOffsets() const;

	// written since the last clearing. The uploader may reorder and merge them
	std::vector<ElementRange>& GetChangedMatrices();
	std::vector<ElementRange>& GetChangedOffsets();

	void ClearChanges();

public: // matrices of the last frame at the same offsets, only kept from ResetHistory on
	// before the calls of Set of a frame: what changed in the last frame has arrived
	void BeginHistoryFrame();

	// the last frame is taken to be this one. Starts the history
	void ResetHistory();

	// stops the history and frees its memory
	void ClearHistory();

	const std::vector<DirectX::XMMATRIX>& GetPreviousMatrices() const;

	// written since the last clearing, as above
	std::vector<ElementRange>& GetChangedPreviousMatrices();

private:
	struct Slot
	{
		unsigned int offset = 0;
		unsigned int count = 0; // 0 without a skin
		std::uint64_t revision = 0;
	};

private:
	RangeAllocator m_allocator;
	std::vector<Slot> m_slots; // by scene index
	std::vector<DirectX::XMMATRIX> m_matrices;
	std::vector<unsigned int> m_offsets;
	std::vector<ElementRange> m_changedMatrices;
	std::vector<ElementRange> m_changedOffsets;

	std::vector<DirectX::XMMATRIX> m_previous;
	std::vector<ElementRange> m_changedPrevious;
	std::vector<ElementRange> m_unsettled; // ranges whose matrices changed in this frame
	bool m_hasHistory = false;
};
