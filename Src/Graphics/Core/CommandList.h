#pragma once
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "BindableContainer.h"

class Graphics;
class PipelineState;

class RenderTarget;
class QueryHeap;
class DepthStencilViewBase;
class IndexBuffer;
class VertexBuffer;
class RootSignature;
class ConstantBuffer;
class Buffer;
class DescriptorHeapBindable;
class Texture;
class ShaderResourceViewBase;
class RootSignatureConstants;
class DescriptorHeap;
class UnorderedAccessView;
class GraphicsResource;
struct ResourceFootprint;
class GraphicsBuffer;
class GraphicsTexture;
class ViewPort;
class RenderPass;
enum class ResourceDataOperation : uint8_t;


struct ID3D12Resource;

class CommandListState
{
public:
	bool SetRootSignature(RootSignature* _rootSignature);
	bool SetPipelineState(PipelineState* _pipelineState);
	bool SetRootSignatureParam(unsigned int paramIndex, Bindable* rootBindable);
	bool SetVertexBuffer(VertexBuffer* _vertexBuffer);
	bool SetIndexBuffer(IndexBuffer* _indexBuffer);
	bool SetPrimitiveTechnology(D3D_PRIMITIVE_TOPOLOGY _primitiveTechnology);
	bool SetViewPort(ViewPort* _viewPort);

private:
	RootSignature* rootSignature = nullptr;
	PipelineState* pipelineState = nullptr;
	std::vector<Bindable*> rootBindables = {};
	VertexBuffer* vertexBuffer = nullptr;
	IndexBuffer* indexBuffer = nullptr;
	D3D_PRIMITIVE_TOPOLOGY primitiveTechnology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	ViewPort* viewPort = nullptr;
};

#ifdef _DEBUG
	#define SET_COMMAND_LIST_MARKER(CommandList, Str) CommandList->SetMarker(Str)
	#define BEGIN_COMMAND_LIST_EVENT(CommandList, Str) CommandList->BeginEvent(Str)
	#define END_COMMAND_LIST_EVENT(CommandList) CommandList->EndEvent()
#else
	#define SET_COMMAND_LIST_MARKER(CommandList, Str)
	#define BEGIN_COMMAND_LIST_EVENT(CommandList, Str)
	#define END_COMMAND_LIST_EVENT(CommandList)
#endif

class CommandList
{
public:
	CommandList(Graphics& graphics, D3D12_COMMAND_LIST_TYPE type, PipelineState* pPipelineState = nullptr);

public:
	// this function is used to open CommandList, it also resets local allocator
	void Open(Graphics& graphics, PipelineState* pPipelineState = nullptr);

	void Close(Graphics& graphics);

	void DrawIndexed(Graphics& graphics, unsigned int indices, unsigned int baseVertexOffset = 0, unsigned int startIndexOffset = 0, unsigned int instanceCount = 1);

	// without an index buffer
	void Draw(Graphics& graphics, unsigned int vertices, unsigned int instanceCount = 1);

	void Dispatch(Graphics& graphics, unsigned int workToProcessX = 1, unsigned int workToProcessY = 1, unsigned int workToProcessZ = 1);
	
	ID3D12GraphicsCommandList* Get();

	bool IsOpen() const;

public:

#ifdef _DEBUG
	void SetMarker(std::string_view name);

	void BeginEvent(std::string_view name);
	void EndEvent();
#endif

	void BeginRenderPass(Graphics& graphics, RenderPass* renderPass);
	void EndRenderPass(Graphics& graphics);

public:
	// statistics
	void Query(Graphics& graphics, QueryHeap* queryHeap, unsigned int entryIndex, D3D12_QUERY_TYPE queryType);

	void ResolveQuery(Graphics& graphics, QueryHeap* queryHeap, D3D12_QUERY_TYPE queryType, unsigned int entryIndex, unsigned int numEntries, GraphicsBuffer* resultBuffer, unsigned int destOffset);

	// sets resource's previously set target state
	void SetResourceToTargetState(Graphics& graphics, GraphicsResource* resource, unsigned int targetSubresource = 0) const;
	void SetResourcesToTargetStates(Graphics& graphics, GraphicsResource* resource) const;

	void SetResourceState(Graphics& graphics, GraphicsResource* resource, D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = 0) const;
	void SetAllResourcesStates(Graphics& graphics, GraphicsResource* resource, D3D12_RESOURCE_STATES newState) const;

	void SetResourceState(Graphics& graphics, RenderTarget* renderTarget, D3D12_RESOURCE_STATES newState) const;

	void SetResourceState(Graphics& graphics, ID3D12Resource* resource, D3D12_RESOURCE_STATES prevState, D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) const;

	void SetVertexBuffer(Graphics& graphics, VertexBuffer* vertexBuffer);

	void SetIndexBuffer(Graphics& graphics, IndexBuffer* indexBuffer);

	void SetPrimitiveTopology(Graphics& graphics, D3D_PRIMITIVE_TOPOLOGY primitiveTechnology);

	void SetDescriptorHeap(Graphics& graphics, DescriptorHeap* descriptorHeap);
	void SetDescriptorHeap(Graphics& graphics, ID3D12DescriptorHeap* descriptorHeap);

	// after code which set states of its own, so that everything is bound again. Sets the descriptor heap of the engine
	void ForgetState(Graphics& graphics);

	void SetRenderTarget(Graphics& graphics, RenderTarget* renderTarget, DepthStencilViewBase* depthStencilView = nullptr);

	void SetPipelineState(Graphics& graphics, PipelineState* pPipelineState);

	// graphics
	void SetViewPort(Graphics& graphics, ViewPort* viewPort);

	void SetGraphicsRootSignature(Graphics& graphics, RootSignature* rootSignature);

	void SetGraphicsConstBufferView(Graphics& graphics, ConstantBuffer* constBuffer, const RootBinding& binding);

	// root SRV. Both parameters are the same object, the first one is remembered to skip rebinding
	void SetGraphicsDescriptor(Graphics& graphics, Bindable* bindable, const RootSignatureBindable& rootBindable, const RootBinding& binding);
	void SetGraphicsDescriptorTable(Graphics& graphics, DescriptorHeapBindable* descriptorHeapBindable, const RootBinding& binding);
	void SetGraphicsDescriptorTable(Graphics& graphics, ShaderResourceViewBase* srv, const RootBinding& binding);
	void SetGraphicsDescriptorTable(Graphics& graphics, UnorderedAccessView* uav, const RootBinding& binding);

	void SetRootConstants(Graphics& graphics, RootSignatureConstants* constants, const RootBinding& binding);

	void ClearRenderTargetView(Graphics& graphics, RenderTarget* renderTarget);

	void ClearDepthStencilView(Graphics& graphics, DepthStencilViewBase* depthStencilView);

	void ExecuteBundle(Graphics& graphics, CommandList* commandList);

	// compute
	void SetComputeRootSignature(Graphics& graphics, RootSignature* rootSignature);

	void SetComputeConstBufferView(Graphics& graphics, ConstantBuffer* constBuffer, const RootBinding& binding);

	void SetComputeDescriptorTable(Graphics& graphics, ShaderResourceViewBase* srv, const RootBinding& binding);
	void SetComputeDescriptorTable(Graphics& graphics, UnorderedAccessView* uav, const RootBinding& binding);

	void SetComputeRootShaderResourceView(Graphics& graphics, ConstantBuffer* constBuffer, const RootBinding& binding);

	void SetComputeRootUnorderedAccessView(Graphics& graphics, ConstantBuffer* constBuffer, const RootBinding& binding);

	void SetComputeRootConstantBufferView(Graphics& graphics, ConstantBuffer* constBuffer, const RootBinding& binding);

	// copy
	void CopyBufferRegion(Graphics& graphics, ID3D12Resource* dstResource, UINT64 dstOffset, ID3D12Resource* srcResource, UINT64 srcOffset, UINT64 numBytes);

	void CopyTextureRegion(Graphics& graphics, ID3D12Resource* dstResource, ID3D12Resource* srcResource, unsigned int MipMapLvel);
	// a rectangle of the first mip, from a place of a buffer which 'footprint' describes
	void CopyBufferToTextureRegion(Graphics& graphics, ID3D12Resource* dstResource, unsigned int x, unsigned int y, ID3D12Resource* srcResource,
		const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint);

	void CopyBufferToTexture(Graphics& graphics, ID3D12Resource* dstResource, ResourceFootprint& dstFootprint, ID3D12Resource* srcResource, unsigned int MipMapLvel);

	void CopyResource(Graphics& graphics, ID3D12Resource* dstResource, ID3D12Resource* srcResource);


private: // helpers
	D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE GetBeginningOP(ResourceDataOperation op);
	D3D12_RENDER_PASS_ENDING_ACCESS_TYPE GetEndingOP(ResourceDataOperation op);

	D3D12_RENDER_PASS_BEGINNING_ACCESS CreateBeginningAccess(ResourceDataOperation op, auto* resource);
	D3D12_RENDER_PASS_ENDING_ACCESS CreateEndingAccess(ResourceDataOperation op);

private:
	CommandListState m_state;

	std::vector<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>> m_pCommandAllocators;
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList7> pCommandList;
	D3D12_COMMAND_LIST_TYPE m_type;
	bool m_initialized;
	bool m_open;
	unsigned int m_currCommandAllocatorIndex;
};