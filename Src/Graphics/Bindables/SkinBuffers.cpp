#include "SkinBuffers.h"

#include "Scene/SceneLimits.h"

namespace
{
	constexpr unsigned int initialMatrixCapacity = 1024;
}

SkinMatrixBuffer::SkinMatrixBuffer(Graphics& graphics, unsigned int slot)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::VertexShader, slot }, static_cast<unsigned int>(sizeof(DirectX::XMMATRIX)), initialMatrixCapacity)
{

}

BindableType SkinMatrixBuffer::GetBindableType() const
{
	return BindableType::bindable_skinMatrixBuffer;
}

void SkinMatrixBuffer::Update(Graphics& graphics, CommandList* commandList, const std::vector<DirectX::XMMATRIX>& matrices, std::vector<ElementRange>& changed)
{
	UploadRanges(graphics, commandList, matrices.data(), matrices.size(), changed);
}

SkinOffsetBuffer::SkinOffsetBuffer(Graphics& graphics)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::VertexShader, 3 }, static_cast<unsigned int>(sizeof(unsigned int)), SceneLimits::initialTransformCapacity)
{

}

BindableType SkinOffsetBuffer::GetBindableType() const
{
	return BindableType::bindable_skinOffsetBuffer;
}

void SkinOffsetBuffer::Update(Graphics& graphics, CommandList* commandList, const std::vector<unsigned int>& offsets, std::vector<ElementRange>& changed)
{
	UploadRanges(graphics, commandList, offsets.data(), offsets.size(), changed);
}
