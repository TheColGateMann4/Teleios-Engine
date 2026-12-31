#pragma once
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include "Graphics/Resources/GraphicsTexture.h"
#include "Graphics/TargetSize.h"

class Graphics;

enum class DepthStencilType
{
	unknown,
	singleResource,
	multiResource,
	array
};

class DepthStencilViewBase
{
protected:
	DepthStencilViewBase(Graphics& graphics, unsigned int numDescriptors);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const = 0;

	virtual const GraphicsTexture* GetResource(Graphics& graphics) const = 0;
	virtual GraphicsTexture* GetResource(Graphics& graphics) = 0;

	virtual DepthStencilType GetDepthStencilType() const = 0;

	virtual DXGI_FORMAT GetFormat() const = 0;

	virtual DepthStencilClearValue GetClearValue() const = 0;

protected:
	void CreateDSV(Graphics& graphics, D3D12_CPU_DESCRIPTOR_HANDLE& descriptor, GraphicsTexture* texture);
	void CreateDSVArraySlice(Graphics& graphics, D3D12_CPU_DESCRIPTOR_HANDLE& descriptor, GraphicsTexture* texture, unsigned int arraySlice);

protected:
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_descriptorHeap = {};
};

class DepthStencilView : public DepthStencilViewBase
{
public:
	 DepthStencilView(Graphics& graphics);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;

	virtual const GraphicsTexture* GetResource(Graphics& graphics) const override;
	virtual GraphicsTexture* GetResource(Graphics& graphics) override;

	virtual DepthStencilType GetDepthStencilType() const override;

	virtual DXGI_FORMAT GetFormat() const override;

	virtual DepthStencilClearValue GetClearValue() const override;

private:
	D3D12_CPU_DESCRIPTOR_HANDLE m_descriptor;
	GraphicsTexture m_texture;
};


class DepthStencilViewMultiResource : public DepthStencilViewBase
{
public:
	// without dimensions the textures follow 'followedSize'
	DepthStencilViewMultiResource(Graphics& graphics, DirectX::XMFLOAT2 dimensions = {}, TargetSize followedSize = TargetSize::Render);

public:
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;

	virtual const GraphicsTexture* GetResource(Graphics& graphics) const override;
	virtual GraphicsTexture* GetResource(Graphics& graphics) override;

	const GraphicsTexture* GetResource(unsigned int i) const;
	GraphicsTexture* GetResource(unsigned int i);

	virtual DepthStencilType GetDepthStencilType() const override;

	virtual DXGI_FORMAT GetFormat() const override;

	virtual DepthStencilClearValue GetClearValue() const override;

	// takes the followed size again, where no size was given. The GraphicsTexture objects stay, views of them have to be written again
	void Resize(Graphics& graphics);

	// used by the next Resize
	void SetDimensions(DirectX::XMFLOAT2 dimensions);

private:
	GraphicsTexture CreateTexture(Graphics& graphics) const;

private:
	std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> m_descriptors;
	std::vector<std::shared_ptr<GraphicsTexture>> m_textures;
	DirectX::XMFLOAT2 m_requestedDimensions; // zero follows m_followedSize
	TargetSize m_followedSize;
};

// one texture with several slices, each with its own view. One copy for all frames, since all work is on one queue
class DepthStencilViewArray : public DepthStencilViewBase
{
public:
	DepthStencilViewArray(Graphics& graphics, unsigned int size, unsigned int slices);

public:
	// descriptor of the current slice
	virtual const D3D12_CPU_DESCRIPTOR_HANDLE& GetDescriptor(Graphics& graphics) const override;

	virtual const GraphicsTexture* GetResource(Graphics& graphics) const override;
	virtual GraphicsTexture* GetResource(Graphics& graphics) override;

	virtual DepthStencilType GetDepthStencilType() const override;

	virtual DXGI_FORMAT GetFormat() const override;

	virtual DepthStencilClearValue GetClearValue() const override;

	void SetCurrentSlice(unsigned int slice);

private:
	std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> m_descriptors; // one for each slice
	GraphicsTexture m_texture;

	unsigned int m_currentSlice = 0;
};
