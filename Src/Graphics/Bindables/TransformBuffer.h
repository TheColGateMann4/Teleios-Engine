#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "UploadedBuffer.h"

// world matrices of meshes, indexed by scene index. Only changed ones are uploaded
class TransformBuffer : public UploadedBuffer
{
public:
	TransformBuffer(Graphics& graphics, unsigned int slot = 0); // t0, t4 for those of the last frame

public:
	virtual BindableType GetBindableType() const override;

	// records the copies of the changed transforms, has to be called before any draw of the frame
	// 'changedIndices' may get reordered
	void Update(Graphics& graphics, CommandList* commandList, const std::vector<DirectX::XMMATRIX>& transforms, std::vector<unsigned int>& changedIndices);

private:
	struct Range
	{
		unsigned int begin;
		unsigned int end; // one past the last element
	};

private:
	// merges the indices into ranges, which sorts them unless much of the buffer changed
	void BuildRanges(std::vector<unsigned int>& changedIndices, size_t transformCount);

private:
	std::vector<Range> m_ranges; // kept to reuse the memory
};
