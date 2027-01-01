#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include <vector>

class Graphics;
class CommandList;

struct ResourceFootprint
{
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
	UINT numRows = 0;
	UINT64 rowSizeInBytes = 0;
	UINT64 totalBytes = 0;
};

enum class GraphicsResourceType
{
	unknown,
	texture,
	buffer
};

class GraphicsResource
{
public:
	enum class CPUAccess
	{
		readwrite,
		write,
		notavailable,
		unknown
	};

protected:
	struct ResourceStates
	{
		D3D12_RESOURCE_STATES currentState = D3D12_RESOURCE_STATE_COMMON;
		D3D12_RESOURCE_STATES targetState = D3D12_RESOURCE_STATE_COMMON;
	};

protected:
	GraphicsResource(DXGI_FORMAT format, CPUAccess cpuAccess, D3D12_RESOURCE_STATES targetState);

public:
	virtual ~GraphicsResource();
	GraphicsResource(GraphicsResource&&) noexcept = default;
	GraphicsResource& operator=(GraphicsResource&&) noexcept = default;

public:
	// while one lives, resources which are destroyed on its thread hand their D3D12 resource over to 'released'
	// instead of releasing it
	class ReleaseCollector
	{
	public:
		ReleaseCollector(std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& released);
		ReleaseCollector(const ReleaseCollector&) = delete;
		~ReleaseCollector();
	};

public:
	ID3D12Resource* GetResource() const;

	void CopyResourcesTo(Graphics& graphics, CommandList* copyCommandList, GraphicsResource* dst);
	virtual void CopyResourcesToTexture(Graphics& graphics, CommandList* copyCommandList, GraphicsResource* dst, int targetMip = 0) = 0;

public:
	ResourceFootprint GetResourceFootprint(Graphics& graphics, unsigned int targetSubresource = 0);

public:
	DXGI_FORMAT GetFormat() const;
	D3D12_GPU_VIRTUAL_ADDRESS GetGPUAddress() const;

	virtual D3D12_RESOURCE_STATES GetResourceState(unsigned int targetSubresource = 0) const;
	virtual D3D12_RESOURCE_STATES GetResourceTargetState(unsigned int targetSubresource = 0);
	virtual void SetAllResourceStates(D3D12_RESOURCE_STATES newState);
	virtual void SetResourceState(D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = 0);
	virtual void SetTargetResourceState(D3D12_RESOURCE_STATES newState, unsigned int targetSubresource = 0);

	CPUAccess GetCPUAccess() const;

	virtual GraphicsResourceType GetResourceType() = 0;

protected:
	static D3D12_CPU_PAGE_PROPERTY GetHardwareHeapUsagePropety(CPUAccess cpuAccess);
	static D3D12_MEMORY_POOL GetHardwareHeapMemoryPool(CPUAccess cpuAccess);
	static D3D12_HEAP_TYPE GetHardwareHeapType(CPUAccess cpuAccess);

protected:
	Microsoft::WRL::ComPtr<ID3D12Resource> m_pResource;
	DXGI_FORMAT m_format;
	CPUAccess m_cpuAccess;
	ResourceStates m_state;
};