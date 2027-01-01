#include "Graphics/Core/DescriptorHeap.h"
#include "Graphics.h"
#include "Macros/ErrorMacros.h"

#define INITIAL_DESCRIPTOR_HEAP_SIZE 4096
// room for descriptors which are allocated without a request
#define DESCRIPTOR_HEAP_MARGIN 256

void DescriptorHeap::Initialize(Graphics& graphics)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to initialize DescriptorHeap twice", m_initialized);

	m_allocator = DescriptorAllocator(INITIAL_DESCRIPTOR_HEAP_SIZE, DESCRIPTOR_HEAP_MARGIN);
	CreateHeaps(graphics, m_allocator.GetCapacity());

	m_descriptorIncrementSize = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	m_initialized = true;
}

void DescriptorHeap::RequestMoreSpace(unsigned int space)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to request space before DescriptorHeap was initialized", !m_initialized);

	m_allocator.Request(space);
}

void DescriptorHeap::Free(unsigned int descriptorOffset)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to free a descriptor before DescriptorHeap was initialized", !m_initialized);

	m_allocator.Free(descriptorOffset);
}

std::shared_ptr<void> DescriptorHeap::MakeOwner(unsigned int descriptorOffset)
{
	return std::shared_ptr<void>(static_cast<void*>(this), [this, lifetime = std::weak_ptr<void>(m_lifetime), descriptorOffset](void*)
		{
			if (!lifetime.expired())
				Free(descriptorOffset);
		});
}

DescriptorHeap::DescriptorInfo DescriptorHeap::GetHandle(unsigned int descriptorOffset) const
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to get a handle before DescriptorHeap was initialized", !m_initialized);
	THROW_INTERNAL_ERROR_IF("Tried to get descriptor handle out of bounds", descriptorOffset >= m_allocator.GetCapacity());

	return BuildDescriptorInfo(descriptorOffset);
}

DescriptorHeap::DescriptorInfo DescriptorHeap::GetNextHandle()
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to get a handle before DescriptorHeap was initialized", !m_initialized);

	return BuildDescriptorInfo(m_allocator.Allocate());
}

void DescriptorHeap::CreateShaderResourceView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc)
{
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	THROW_INFO_ERROR(device->CreateShaderResourceView(resource, desc, GetCpuHandle(pMasterHeap.Get(), descriptorOffset)));
	THROW_INFO_ERROR(device->CreateShaderResourceView(resource, desc, GetCpuHandle(pDescriptorHeap.Get(), descriptorOffset)));
}

void DescriptorHeap::CreateUnorderedAccessView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc)
{
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	THROW_INFO_ERROR(device->CreateUnorderedAccessView(resource, nullptr, desc, GetCpuHandle(pMasterHeap.Get(), descriptorOffset)));
	THROW_INFO_ERROR(device->CreateUnorderedAccessView(resource, nullptr, desc, GetCpuHandle(pDescriptorHeap.Get(), descriptorOffset)));
}

ID3D12DescriptorHeap* DescriptorHeap::Get() const
{
	return pDescriptorHeap.Get();
}

void DescriptorHeap::Update(Graphics& graphics)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to update DescriptorHeap before it was initialized", !m_initialized);

	if (!m_allocator.NeedsGrowth())
		return;

	const unsigned int newCapacity = m_allocator.GetNeededCapacity();
	const unsigned int usedCount = m_allocator.GetEndIndex();
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	auto pOldMasterHeap = std::move(pMasterHeap);
	auto pOldDescriptorHeap = std::move(pDescriptorHeap);

	CreateHeaps(graphics, newCapacity);

	if (usedCount > 0)
	{
		THROW_INFO_ERROR(device->CopyDescriptorsSimple(
			usedCount,
			pMasterHeap->GetCPUDescriptorHandleForHeapStart(),
			pOldMasterHeap->GetCPUDescriptorHandleForHeapStart(),
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)
		);

		THROW_INFO_ERROR(device->CopyDescriptorsSimple(
			usedCount,
			pDescriptorHeap->GetCPUDescriptorHandleForHeapStart(),
			pMasterHeap->GetCPUDescriptorHandleForHeapStart(),
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)
		);
	}

	m_allocator.SetCapacity(newCapacity);

	// frames in flight still use the old heaps
	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pOldMasterHeap));
	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pOldDescriptorHeap));
}

DescriptorHeap::DescriptorInfo DescriptorHeap::BuildDescriptorInfo(unsigned int index) const
{
	DescriptorInfo descriptorInfo = {};
	descriptorInfo.descriptorCpuHandle = GetCpuHandle(pMasterHeap.Get(), index);
	descriptorInfo.descriptorHeapGpuHandle = pDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	descriptorInfo.descriptorHeapGpuHandle.ptr += static_cast<UINT64>(m_descriptorIncrementSize) * index;
	descriptorInfo.offsetInDescriptorFromStart = index;
	return descriptorInfo;
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::GetCpuHandle(ID3D12DescriptorHeap* heap, unsigned int index) const
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(m_descriptorIncrementSize) * index;
	return handle;
}

void DescriptorHeap::CreateHeaps(Graphics& graphics, unsigned int numDescriptors)
{
	HRESULT hr;

	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	D3D12_DESCRIPTOR_HEAP_DESC masterDesc = {};
	masterDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	masterDesc.NumDescriptors = numDescriptors;
	masterDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	masterDesc.NodeMask = 0;
	THROW_ERROR(device->CreateDescriptorHeap(&masterDesc, IID_PPV_ARGS(&pMasterHeap)));

	D3D12_DESCRIPTOR_HEAP_DESC visibleDesc = masterDesc;
	visibleDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	THROW_ERROR(device->CreateDescriptorHeap(&visibleDesc, IID_PPV_ARGS(&pDescriptorHeap)));
}
