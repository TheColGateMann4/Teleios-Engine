#include "DepthStencilView.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/Graphics.h"

DepthStencilViewBase::DepthStencilViewBase(Graphics& graphics, unsigned int numDescriptors)
{
	HRESULT hr;

	// creating desriptor heap
	{
		D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
		descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		descriptorHeapDesc.NumDescriptors = numDescriptors;
		descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		descriptorHeapDesc.NodeMask = 0;

		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(
			&descriptorHeapDesc,
			IID_PPV_ARGS(&m_descriptorHeap)
		));
	}
}

void DepthStencilViewBase::CreateDSV(Graphics& graphics, D3D12_CPU_DESCRIPTOR_HANDLE& descriptor, GraphicsTexture* texture)
{
	D3D12_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc = {};
	depthStencilViewDesc.Format = texture->GetFormat();
	depthStencilViewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	depthStencilViewDesc.Flags = D3D12_DSV_FLAG_NONE;
	depthStencilViewDesc.Texture2D.MipSlice = 0;

	THROW_INFO_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDepthStencilView(
		texture->GetResource(),
		&depthStencilViewDesc,
		descriptor
	));
}

void DepthStencilViewBase::CreateDSVArraySlice(Graphics& graphics, D3D12_CPU_DESCRIPTOR_HANDLE& descriptor, GraphicsTexture* texture, unsigned int arraySlice)
{
	D3D12_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc = {};
	depthStencilViewDesc.Format = texture->GetFormat();
	depthStencilViewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
	depthStencilViewDesc.Flags = D3D12_DSV_FLAG_NONE;
	depthStencilViewDesc.Texture2DArray.MipSlice = 0;
	depthStencilViewDesc.Texture2DArray.FirstArraySlice = arraySlice;
	depthStencilViewDesc.Texture2DArray.ArraySize = 1;

	THROW_INFO_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDepthStencilView(
		texture->GetResource(),
		&depthStencilViewDesc,
		descriptor
	));
}

DepthStencilView::DepthStencilView(Graphics& graphics)
	:
	DepthStencilViewBase(graphics, 1),
	m_texture(graphics, GraphicsTextureDimensions(graphics.GetRenderWidth(), graphics.GetRenderHeight()), DXGI_FORMAT_D24_UNORM_S8_UINT, DepthStencilClearValue(1.0f, 0), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
{
	CreateDSV(graphics, m_descriptor, &m_texture);
}

const D3D12_CPU_DESCRIPTOR_HANDLE& DepthStencilView::GetDescriptor(Graphics& graphics) const
{
	return m_descriptor;
}

const GraphicsTexture* DepthStencilView::GetResource(Graphics& graphics) const
{
	return &m_texture;
}

GraphicsTexture* DepthStencilView::GetResource(Graphics& graphics)
{
	return &m_texture;
}

DepthStencilType DepthStencilView::GetDepthStencilType() const
{
	return DepthStencilType::singleResource;
}

DXGI_FORMAT DepthStencilView::GetFormat() const
{
	return m_texture.GetFormat();
}

DepthStencilClearValue DepthStencilView::GetClearValue() const
{
	return m_texture.GetDepthStencilClearValue();
}

DepthStencilViewMultiResource::DepthStencilViewMultiResource(Graphics& graphics, DirectX::XMFLOAT2 dimensions, TargetSize followedSize)
	:
	DepthStencilViewBase(graphics, graphics.GetBufferCount()),
	m_requestedDimensions(dimensions),
	m_followedSize(followedSize)
{
	unsigned int numBuffers = graphics.GetBufferCount();

	m_textures.reserve(numBuffers);
	m_descriptors.resize(numBuffers);

	for(int i = 0; i < numBuffers; i++)
	{
		m_textures.push_back(std::make_shared<GraphicsTexture>(CreateTexture(graphics)));
		
		D3D12_CPU_DESCRIPTOR_HANDLE& descriptor = m_descriptors.at(i);
		descriptor = m_descriptorHeap->GetCPUDescriptorHandleForHeapStart();
		descriptor.ptr += graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV) * i;
		
		CreateDSV(graphics, descriptor, m_textures.at(i).get());
	}
}

void DepthStencilViewMultiResource::Resize(Graphics& graphics)
{
	for (size_t i = 0; i < m_textures.size(); i++)
	{
		*m_textures.at(i) = CreateTexture(graphics);

		CreateDSV(graphics, m_descriptors.at(i), m_textures.at(i).get());
	}
}

void DepthStencilViewMultiResource::SetDimensions(DirectX::XMFLOAT2 dimensions)
{
	m_requestedDimensions = dimensions;
}

GraphicsTexture DepthStencilViewMultiResource::CreateTexture(Graphics& graphics) const
{
	const DirectX::XMUINT2 followed = graphics.GetSize(m_followedSize);
	const unsigned int width = m_requestedDimensions.x == 0.0f ? followed.x : static_cast<unsigned int>(m_requestedDimensions.x);
	const unsigned int height = m_requestedDimensions.y == 0.0f ? followed.y : static_cast<unsigned int>(m_requestedDimensions.y);

	return GraphicsTexture(graphics, GraphicsTextureDimensions(width, height), DXGI_FORMAT_D24_UNORM_S8_UINT, DepthStencilClearValue(1.0f, 0), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
}

const D3D12_CPU_DESCRIPTOR_HANDLE& DepthStencilViewMultiResource::GetDescriptor(Graphics& graphics) const
{
	return m_descriptors.at(graphics.GetCurrentBufferIndex());
}

const GraphicsTexture* DepthStencilViewMultiResource::GetResource(Graphics& graphics) const
{
	return GetResource(graphics.GetCurrentBufferIndex());
}

GraphicsTexture* DepthStencilViewMultiResource::GetResource(Graphics& graphics)
{
	return GetResource(graphics.GetCurrentBufferIndex());
}

const GraphicsTexture* DepthStencilViewMultiResource::GetResource(unsigned int i) const
{
	return m_textures.at(i).get();
}

GraphicsTexture* DepthStencilViewMultiResource::GetResource(unsigned int i)
{
	return m_textures.at(i).get();
}

DepthStencilType DepthStencilViewMultiResource::GetDepthStencilType() const
{
	return DepthStencilType::multiResource;
}

DXGI_FORMAT DepthStencilViewMultiResource::GetFormat() const
{
	THROW_INTERNAL_ERROR_IF("Depth Stencil didn't own any resources", m_textures.empty());

	return m_textures.front()->GetFormat();
}

DepthStencilClearValue DepthStencilViewMultiResource::GetClearValue() const
{
	THROW_INTERNAL_ERROR_IF("Depth Stencil didn't own any resources", m_textures.empty());

	return m_textures.front()->GetDepthStencilClearValue();
}

DepthStencilViewArray::DepthStencilViewArray(Graphics& graphics, unsigned int size, unsigned int slices)
	:
	DepthStencilViewBase(graphics, slices),
	m_texture(graphics, GraphicsTextureDimensions(size, size, 1, slices), DXGI_FORMAT_D24_UNORM_S8_UINT, DepthStencilClearValue(1.0f, 0), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
{
	m_descriptors.resize(slices);

	for (unsigned int i = 0; i < slices; i++)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE& descriptor = m_descriptors.at(i);
		descriptor = m_descriptorHeap->GetCPUDescriptorHandleForHeapStart();
		descriptor.ptr += graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV) * i;

		CreateDSVArraySlice(graphics, descriptor, &m_texture, i);
	}
}

const D3D12_CPU_DESCRIPTOR_HANDLE& DepthStencilViewArray::GetDescriptor(Graphics& graphics) const
{
	return m_descriptors.at(m_currentSlice);
}

const GraphicsTexture* DepthStencilViewArray::GetResource(Graphics& graphics) const
{
	return &m_texture;
}

GraphicsTexture* DepthStencilViewArray::GetResource(Graphics& graphics)
{
	return &m_texture;
}

DepthStencilType DepthStencilViewArray::GetDepthStencilType() const
{
	return DepthStencilType::array;
}

DXGI_FORMAT DepthStencilViewArray::GetFormat() const
{
	return m_texture.GetFormat();
}

DepthStencilClearValue DepthStencilViewArray::GetClearValue() const
{
	return m_texture.GetDepthStencilClearValue();
}

void DepthStencilViewArray::SetCurrentSlice(unsigned int slice)
{
	m_currentSlice = slice;
}
