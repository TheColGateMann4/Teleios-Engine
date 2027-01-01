#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include "GraphicsResource.h"

class Graphics;
class Pipeline;
class GraphicsBuffer;

using RenderTargetClearValue = DirectX::XMFLOAT4;

struct DepthStencilClearValue
{
	float depth;
	uint8_t stencil;
};

struct GraphicsTextureDimensions
{
	unsigned int width;
	unsigned int height;
	unsigned int mipLevels = 1;
	unsigned int arraySize = 1;
};

enum class GraphicsTextureType
{
	unkown,
	renderTarget,
	depthStencil
};

class GraphicsTexture : public GraphicsResource
{
private:
	union ClearValue
	{
		RenderTargetClearValue renderTarget;
		DepthStencilClearValue depthStencil;
	};

public:
	// default resource constructor for textures
	GraphicsTexture(Graphics& graphics, GraphicsTextureDimensions dimensions, DXGI_FORMAT format, CPUAccess cpuAccess = CPUAccess::notavailable, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

	// Render Target resource constructor
	GraphicsTexture(Graphics& graphics, GraphicsTextureDimensions dimensions, DXGI_FORMAT format, RenderTargetClearValue clearValue, CPUAccess cpuAccess = CPUAccess::notavailable, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

	// Depth Stencil resource constructor
	GraphicsTexture(Graphics& graphics, GraphicsTextureDimensions dimensions, DXGI_FORMAT format, DepthStencilClearValue clearValue, CPUAccess cpuAccess = CPUAccess::notavailable, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

private:
	void Initialize(Graphics& graphics, D3D12_RESOURCE_FLAGS flags, D3D12_CLEAR_VALUE* clearValue);

public:
	virtual void CopyResourcesToTexture(Graphics& graphics, CommandList* copyCommandList, GraphicsResource* dst, int targetMip = 0) override;

	virtual D3D12_RESOURCE_STATES GetResourceState(unsigned int targetSubresource = 0) const override;
	virtual D3D12_RESOURCE_STATES GetResourceTargetState(unsigned int targetSubresource = 0) override;
	virtual void SetAllResourceStates(D3D12_RESOURCE_STATES newState) override;
	virtual void SetResourceState(D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = 0) override;
	virtual void SetTargetResourceState(D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = 0) override;

	virtual GraphicsResourceType GetResourceType() override;

public:
	void Update(Graphics& graphics, const void* data, unsigned int width, unsigned int height, unsigned int rowPitch, unsigned int targetMip, DXGI_FORMAT format);
	void Update(Graphics& graphics, Pipeline& pipeline, const void* data, unsigned int rowSize, unsigned int numRows, unsigned int rowPitch, unsigned int targetMip, DXGI_FORMAT format);

public:
	// of one mip, for a texture without CPU access. Creating it may be done by every thread, copying it records into the command list
	std::shared_ptr<GraphicsBuffer> CreateUploadBuffer(Graphics& graphics, const void* data, unsigned int rowSize, unsigned int rows, unsigned int rowPitch, unsigned int targetMip);

	// the buffer is released when the GPU is done with it
	void CopyUploadBuffer(Graphics& graphics, Pipeline& pipeline, std::shared_ptr<GraphicsBuffer> uploadBuffer, unsigned int targetMip);

public:
	GraphicsTextureDimensions GetDimensions() const;

	RenderTargetClearValue GetRenderTargetClearValue() const;
	DepthStencilClearValue GetDepthStencilClearValue() const;

private:
	void UpdateUsingTempResource(Graphics& graphics, Pipeline& pipeline, const void* data, unsigned int rowSize, unsigned int rows, unsigned int rowPitch, unsigned int targetMip = 0);
	void UpdateLocalResource(Graphics& graphics, const void* data, unsigned int width, unsigned int height, DXGI_FORMAT format);

	static int GetPixelSize(DXGI_FORMAT format);

private:
	GraphicsTextureDimensions m_dimensions;
	GraphicsTextureType m_type = GraphicsTextureType::unkown;
	std::vector<ResourceStates> m_states;
	ClearValue m_clearValue;
};