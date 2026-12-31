#pragma once
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include "Bindable.h"
#include "Graphics/Resources/GraphicsTexture.h"

class Graphics;

enum class RenderTargetType
{
	unknown,
	surface,
	swapChain,
	backBuffer,
	scaled
};

class RenderTarget : public Bindable, public CommandListBindable
{
protected:
	struct NonOwningRenderTargetData
	{
		Microsoft::WRL::ComPtr<ID3D12Resource> pRenderTarget;
		D3D12_CPU_DESCRIPTOR_HANDLE descriptorHandle;
		D3D12_RESOURCE_STATES state;
	};
	struct OwningRenderTargetData
	{
		D3D12_CPU_DESCRIPTOR_HANDLE descriptorHandle;
		std::shared_ptr<GraphicsTexture> texture;
	};

protected:
	RenderTarget(DXGI_FORMAT format);

public:
	virtual ~RenderTarget() = default;

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const = 0;
	virtual ID3D12Resource* GetResource(Graphics& graphics) const = 0;

	virtual void BindToCommandList(Graphics& graphics, CommandList* commandList) override;

	DXGI_FORMAT GetFormat() const;

	virtual D3D12_RESOURCE_STATES GetResourceState(Graphics& graphics) const = 0;
	virtual void SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState) = 0;

	virtual BindableType GetBindableType() const override;

	virtual RenderTargetType GetRenderTargetType() const = 0;

	virtual RenderTargetClearValue GetClearValue() const;

protected:
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_pDescriptorHeap;
	DXGI_FORMAT m_format;
};

// RenderTarget wrapper around single resource
class SurfaceRenderTarget : public RenderTarget
{
public:
	SurfaceRenderTarget(Graphics& graphics, DXGI_FORMAT format, ID3D12Resource* pResource);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;
	virtual ID3D12Resource* GetResource(Graphics& graphics) const override;

	virtual D3D12_RESOURCE_STATES GetResourceState(Graphics& graphics) const override;
	virtual void SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState) override;

	virtual RenderTargetType GetRenderTargetType() const override;

private:
	NonOwningRenderTargetData m_renderTarget;
};

// Wrapper around back buffer resources provided by swapchain
class SwapChainRenderTarget : public RenderTarget
{
public:
	SwapChainRenderTarget(Graphics& graphics, DXGI_FORMAT format, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& bufferList);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;
	virtual ID3D12Resource* GetResource(Graphics& graphics) const override;

	virtual D3D12_RESOURCE_STATES GetResourceState(Graphics& graphics) const override;
	virtual void SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState) override;

	virtual RenderTargetType GetRenderTargetType() const override;

	// drops the references to the swap chain buffers, needed before the swap chain can be resized
	void ReleaseBuffers();

	void SetBuffers(Graphics& graphics, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& bufferList);

private:
	std::vector<NonOwningRenderTargetData> m_renderTargets;
};

// Owning object that creates and holds RT resources
class BackBufferRenderTarget : public RenderTarget
{
public:
	// without a size the targets are of the size of the window
	BackBufferRenderTarget(Graphics& graphics, DXGI_FORMAT format, DirectX::XMUINT2 size = {});

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;
	virtual ID3D12Resource* GetResource(Graphics& graphics) const override;
	GraphicsTexture* GetTexture(Graphics& graphics) const;
	GraphicsTexture* GetTexture(unsigned int i) const;

	virtual D3D12_RESOURCE_STATES GetResourceState(Graphics& graphics) const override;
	virtual void SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState) override;

	virtual RenderTargetType GetRenderTargetType() const override;

	virtual RenderTargetClearValue GetClearValue() const override;

	// takes the size of the window again. The GraphicsTexture objects stay, views of them have to be written again
	void Resize(Graphics& graphics);
	void Resize(Graphics& graphics, DirectX::XMUINT2 size);

private:
	void CreateRenderTargetViewOf(Graphics& graphics, const OwningRenderTargetData& renderTargetData) const;

	GraphicsTexture CreateTexture(Graphics& graphics) const;

private:
	std::vector<OwningRenderTargetData> m_ownedRenderTargets;
	DirectX::XMUINT2 m_requestedSize; // zero follows the window
};

// a single texture of a part of the window, for passes which write and read it within one frame.
// It has 1x1 pixels until Allocate, so that effects which are off cost nothing
class ScaledRenderTarget : public RenderTarget
{
public:
	// each level halves the size of the window
	ScaledRenderTarget(Graphics& graphics, DXGI_FORMAT format, unsigned int level);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;
	virtual ID3D12Resource* GetResource(Graphics& graphics) const override;

	virtual D3D12_RESOURCE_STATES GetResourceState(Graphics& graphics) const override;
	virtual void SetResourceState(Graphics& graphics, D3D12_RESOURCE_STATES newState) override;

	virtual RenderTargetType GetRenderTargetType() const override;

	// stays the same object, views of it have to be written again after Allocate and Resize
	GraphicsTexture* GetTexture();

	DirectX::XMUINT2 GetSize() const;

	// takes the size of the window. The GPU must not use the old texture anymore
	void Allocate(Graphics& graphics);

	// back to 1x1, the GPU must not use the old texture anymore
	void Release(Graphics& graphics);

	// after the window changed its size
	void Resize(Graphics& graphics);

private:
	GraphicsTexture CreateTexture(Graphics& graphics) const;
	void CreateView(Graphics& graphics);

private:
	std::unique_ptr<GraphicsTexture> m_texture;
	D3D12_CPU_DESCRIPTOR_HANDLE m_descriptorHandle = {};
	unsigned int m_level;
	bool m_allocated = false;
};