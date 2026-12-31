#include "RenderTarget.h"
#include "Graphics/Core/Graphics.h"
#include "Macros/ErrorMacros.h"

#include "Graphics/Core/CommandList.h"

/*
			// Render Target
*/

RenderTarget::RenderTarget(DXGI_FORMAT format)
	:
	m_format(format)
{

}

void RenderTarget::BindToCommandList(Graphics& graphics, CommandList* commandList)
{
	commandList->SetRenderTarget(graphics, this, nullptr); // if we pass nullptr as DS then none is bound; valid
}

DXGI_FORMAT RenderTarget::GetFormat() const
{
	return m_format;
}

BindableType RenderTarget::GetBindableType() const
{
	return BindableType::bindable_renderTarget;
}

RenderTargetClearValue RenderTarget::GetClearValue() const
{
	return RenderTargetClearValue(0.0f, 0.0f, 0.0f, 0.0f);
}

/*
			// Surface Render Target
*/

SurfaceRenderTarget::SurfaceRenderTarget(Graphics& graphics, DXGI_FORMAT format, ID3D12Resource* pResource)
	:
	RenderTarget(format)
{
	HRESULT hr;

	// creating descriptor for RTV
	{
		D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
		descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		descriptorHeapDesc.NumDescriptors = 1;
		descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		descriptorHeapDesc.NodeMask = 0;

		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&m_pDescriptorHeap)));
	}

	pResource->QueryInterface(m_renderTarget.pRenderTarget.GetAddressOf());

	// creating render target view
	{
		D3D12_RENDER_TARGET_VIEW_DESC renderTargetViewDesc = {};
		renderTargetViewDesc.Format = m_format;
		renderTargetViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		renderTargetViewDesc.Texture2D = D3D12_TEX2D_RTV{};

		m_renderTarget.descriptorHandle = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();

		graphics.GetDeviceResources().GetDevice()->CreateRenderTargetView(pResource, &renderTargetViewDesc, m_renderTarget.descriptorHandle);
	}

	m_renderTarget.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
}

const D3D12_CPU_DESCRIPTOR_HANDLE& SurfaceRenderTarget::GetDescriptor(Graphics& graphics) const
{
	return m_renderTarget.descriptorHandle;
}

ID3D12Resource* SurfaceRenderTarget::GetResource(Graphics& graphics) const
{
	return m_renderTarget.pRenderTarget.Get();
}

D3D12_RESOURCE_STATES SurfaceRenderTarget::GetResourceState(Graphics& graphics) const
{
	return m_renderTarget.state;
}

void SurfaceRenderTarget::SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState)
{
	m_renderTarget.state = newState;
}

RenderTargetType SurfaceRenderTarget::GetRenderTargetType() const
{
	return RenderTargetType::surface;
}

/*
			// Wrapper around back buffer resources provided by swapchain
*/

SwapChainRenderTarget::SwapChainRenderTarget(Graphics& graphics, DXGI_FORMAT format, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& bufferList)
	:
	RenderTarget(format)
{
	HRESULT hr;

	const size_t numBuffers = bufferList.size();

	// creating descriptor for all RTV's
	{
		D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
		descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		descriptorHeapDesc.NumDescriptors = numBuffers;
		descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		descriptorHeapDesc.NodeMask = 0;

		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&m_pDescriptorHeap)));
	}

	SetBuffers(graphics, bufferList);
}

void SwapChainRenderTarget::ReleaseBuffers()
{
	m_renderTargets.clear();
}

void SwapChainRenderTarget::SetBuffers(Graphics& graphics, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& bufferList)
{
	UINT accumulatedSizeOfDescriptor = 0;
	static const UINT sizeOfRTVDescriptor = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	// getting space in vector before the pushes
	m_renderTargets.reserve(bufferList.size());

	for(auto& pResource : bufferList)
	{
		NonOwningRenderTargetData renderTargetData;

		pResource->QueryInterface(renderTargetData.pRenderTarget.GetAddressOf());

		// creating render target view
		{
			D3D12_RENDER_TARGET_VIEW_DESC renderTargetViewDesc = {};
			renderTargetViewDesc.Format = m_format;
			renderTargetViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
			renderTargetViewDesc.Texture2D = D3D12_TEX2D_RTV{};

			renderTargetData.descriptorHandle = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
			renderTargetData.descriptorHandle.ptr += static_cast<SIZE_T>(accumulatedSizeOfDescriptor);

			accumulatedSizeOfDescriptor += sizeOfRTVDescriptor;

			graphics.GetDeviceResources().GetDevice()->CreateRenderTargetView(renderTargetData.pRenderTarget.Get(), &renderTargetViewDesc, renderTargetData.descriptorHandle);
		}

		// setting state
		renderTargetData.state = D3D12_RESOURCE_STATE_PRESENT;

		m_renderTargets.push_back(std::move(renderTargetData));
	}
}

const D3D12_CPU_DESCRIPTOR_HANDLE& SwapChainRenderTarget::GetDescriptor(Graphics& graphics) const
{
	return m_renderTargets.at(graphics.GetCurrentBufferIndex()).descriptorHandle;
}

ID3D12Resource* SwapChainRenderTarget::GetResource(Graphics& graphics) const
{
	return m_renderTargets.at(graphics.GetCurrentBufferIndex()).pRenderTarget.Get();
}

D3D12_RESOURCE_STATES SwapChainRenderTarget::GetResourceState(Graphics& graphics) const
{
	return m_renderTargets.at(graphics.GetCurrentBufferIndex()).state;
}

void SwapChainRenderTarget::SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState)
{
	m_renderTargets.at(graphics.GetCurrentBufferIndex()).state = newState;
}

RenderTargetType SwapChainRenderTarget::GetRenderTargetType() const
{
	return RenderTargetType::swapChain;
}

/*
			// Render Target for back buffer
*/

BackBufferRenderTarget::BackBufferRenderTarget(Graphics& graphics, DXGI_FORMAT format, DirectX::XMUINT2 size, TargetSize followedSize, D3D12_RESOURCE_FLAGS additionalFlags)
	:
	RenderTarget(format),
	m_requestedSize(size),
	m_followedSize(followedSize),
	m_additionalFlags(additionalFlags)
{
	HRESULT hr;
	
	const unsigned int numBuffers = graphics.GetBufferCount();

	UINT accumulatedSizeOfDescriptor = 0;
	static const UINT sizeOfRTVDescriptor = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	// creating descriptor for all RTV's
	{
		D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
		descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		descriptorHeapDesc.NumDescriptors = numBuffers;
		descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		descriptorHeapDesc.NodeMask = 0;

		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&m_pDescriptorHeap)));
	}

	m_ownedRenderTargets.reserve(graphics.GetBufferCount());

	for (int i = 0; i < graphics.GetBufferCount(); i++)
	{
		OwningRenderTargetData renderTargetData;

		renderTargetData.texture = std::make_shared<GraphicsTexture>(CreateTexture(graphics));

		renderTargetData.descriptorHandle = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
		renderTargetData.descriptorHandle.ptr += static_cast<SIZE_T>(accumulatedSizeOfDescriptor);

		accumulatedSizeOfDescriptor += sizeOfRTVDescriptor;

		CreateRenderTargetViewOf(graphics, renderTargetData);

		m_ownedRenderTargets.push_back(std::move(renderTargetData));
	}
}

void BackBufferRenderTarget::Resize(Graphics& graphics)
{
	for (const OwningRenderTargetData& renderTargetData : m_ownedRenderTargets)
	{
		*renderTargetData.texture = CreateTexture(graphics);

		CreateRenderTargetViewOf(graphics, renderTargetData);
	}
}

void BackBufferRenderTarget::Resize(Graphics& graphics, DirectX::XMUINT2 size)
{
	m_requestedSize = size;

	Resize(graphics);
}

void BackBufferRenderTarget::CreateRenderTargetViewOf(Graphics& graphics, const OwningRenderTargetData& renderTargetData) const
{
	D3D12_RENDER_TARGET_VIEW_DESC renderTargetViewDesc = {};
	renderTargetViewDesc.Format = m_format;
	renderTargetViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	renderTargetViewDesc.Texture2D = D3D12_TEX2D_RTV{};

	graphics.GetDeviceResources().GetDevice()->CreateRenderTargetView(renderTargetData.texture->GetResource(), &renderTargetViewDesc, renderTargetData.descriptorHandle);
}

GraphicsTexture BackBufferRenderTarget::CreateTexture(Graphics& graphics) const
{
	static constexpr DirectX::XMFLOAT4 optimizedClearValue = { 0.01f, 0.02f, 0.03f, 1.0f };

	const DirectX::XMUINT2 followed = graphics.GetSize(m_followedSize);
	const unsigned int width = m_requestedSize.x == 0 ? followed.x : m_requestedSize.x;
	const unsigned int height = m_requestedSize.y == 0 ? followed.y : m_requestedSize.y;

	return GraphicsTexture(graphics, GraphicsTextureDimensions(width, height), m_format, RenderTargetClearValue(optimizedClearValue), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | m_additionalFlags);
}

const D3D12_CPU_DESCRIPTOR_HANDLE& BackBufferRenderTarget::GetDescriptor(Graphics& graphics) const
{
	return m_ownedRenderTargets.at(graphics.GetCurrentBufferIndex()).descriptorHandle;
}

ID3D12Resource* BackBufferRenderTarget::GetResource(Graphics& graphics) const
{
	return m_ownedRenderTargets.at(graphics.GetCurrentBufferIndex()).texture->GetResource();
}

GraphicsTexture* BackBufferRenderTarget::GetTexture(Graphics& graphics) const
{
	return GetTexture(graphics.GetCurrentBufferIndex());
}

GraphicsTexture* BackBufferRenderTarget::GetTexture(unsigned int i) const
{
	return m_ownedRenderTargets.at(i).texture.get();
}

D3D12_RESOURCE_STATES BackBufferRenderTarget::GetResourceState(Graphics& graphics) const
{
	return m_ownedRenderTargets.at(graphics.GetCurrentBufferIndex()).texture->GetResourceState();
}

void BackBufferRenderTarget::SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState)
{
	m_ownedRenderTargets.at(graphics.GetCurrentBufferIndex()).texture->SetResourceState(newState);
}

RenderTargetType BackBufferRenderTarget::GetRenderTargetType() const
{
	return RenderTargetType::backBuffer;
}

RenderTargetClearValue BackBufferRenderTarget::GetClearValue() const
{
	THROW_INTERNAL_ERROR_IF("Render Target didn't own any resources", m_ownedRenderTargets.empty());

	return m_ownedRenderTargets.front().texture->GetRenderTargetClearValue();
}

/*
			// Render Target of a part of the render or output size
*/

ScaledRenderTarget::ScaledRenderTarget(Graphics& graphics, DXGI_FORMAT format, unsigned int level, TargetSize followedSize)
	:
	RenderTarget(format),
	m_level(level),
	m_followedSize(followedSize)
{
	HRESULT hr;

	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	descriptorHeapDesc.NumDescriptors = 1;
	descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	descriptorHeapDesc.NodeMask = 0;

	THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&m_pDescriptorHeap)));

	m_descriptorHandle = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	m_texture = std::make_unique<GraphicsTexture>(CreateTexture(graphics));

	CreateView(graphics);
}

const D3D12_CPU_DESCRIPTOR_HANDLE& ScaledRenderTarget::GetDescriptor(Graphics& graphics) const
{
	return m_descriptorHandle;
}

ID3D12Resource* ScaledRenderTarget::GetResource(Graphics& graphics) const
{
	return m_texture->GetResource();
}

D3D12_RESOURCE_STATES ScaledRenderTarget::GetResourceState(Graphics& graphics) const
{
	return m_texture->GetResourceState();
}

void ScaledRenderTarget::SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState)
{
	m_texture->SetResourceState(newState);
}

RenderTargetType ScaledRenderTarget::GetRenderTargetType() const
{
	return RenderTargetType::scaled;
}

GraphicsTexture* ScaledRenderTarget::GetTexture()
{
	return m_texture.get();
}

DirectX::XMUINT2 ScaledRenderTarget::GetSize() const
{
	const GraphicsTextureDimensions dimensions = m_texture->GetDimensions();

	return { dimensions.width, dimensions.height };
}

void ScaledRenderTarget::Allocate(Graphics& graphics)
{
	m_allocated = true;

	Resize(graphics);
}

void ScaledRenderTarget::Release(Graphics& graphics)
{
	m_allocated = false;

	*m_texture = CreateTexture(graphics);

	CreateView(graphics);
}

void ScaledRenderTarget::Resize(Graphics& graphics)
{
	if (!m_allocated)
		return;

	*m_texture = CreateTexture(graphics);

	CreateView(graphics);
}

GraphicsTexture ScaledRenderTarget::CreateTexture(Graphics& graphics) const
{
	static constexpr DirectX::XMFLOAT4 clearValue = { 0.0f, 0.0f, 0.0f, 0.0f };

	const DirectX::XMUINT2 followed = graphics.GetSize(m_followedSize);
	const unsigned int width = m_allocated ? std::max(followed.x >> m_level, 1u) : 1u;
	const unsigned int height = m_allocated ? std::max(followed.y >> m_level, 1u) : 1u;

	return GraphicsTexture(graphics, GraphicsTextureDimensions(width, height), m_format, RenderTargetClearValue(clearValue), GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
}

void ScaledRenderTarget::CreateView(Graphics& graphics)
{
	D3D12_RENDER_TARGET_VIEW_DESC renderTargetViewDesc = {};
	renderTargetViewDesc.Format = m_format;
	renderTargetViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	renderTargetViewDesc.Texture2D = D3D12_TEX2D_RTV{};

	graphics.GetDeviceResources().GetDevice()->CreateRenderTargetView(m_texture->GetResource(), &renderTargetViewDesc, m_descriptorHandle);
}