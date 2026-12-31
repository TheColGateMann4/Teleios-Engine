#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "UploadedBuffer.h"

// skinning matrices of all skinned meshes (t2, t5 for those of the last frame). Only changed ranges are uploaded
class SkinMatrixBuffer : public UploadedBuffer
{
public:
	SkinMatrixBuffer(Graphics& graphics, unsigned int slot = 2);

public:
	virtual BindableType GetBindableType() const override;

	// records the copies, has to be called before any draw of the frame. 'changed' gets reordered
	void Update(Graphics& graphics, CommandList* commandList, const std::vector<DirectX::XMMATRIX>& matrices, std::vector<ElementRange>& changed);
};

// first skinning matrix for each scene index (t3)
class SkinOffsetBuffer : public UploadedBuffer
{
public:
	SkinOffsetBuffer(Graphics& graphics);

public:
	virtual BindableType GetBindableType() const override;

	void Update(Graphics& graphics, CommandList* commandList, const std::vector<unsigned int>& offsets, std::vector<ElementRange>& changed);
};
