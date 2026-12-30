#include "Graphics/Core/DescriptorHeap.h"
#include "Graphics.h"
#include "Macros/ErrorMacros.h"

#define ADDITIONAL_DESCRIPTOR_HEAP_SIZE 4096

void DescriptorHeap::Initialize(Graphics& graphics)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to initialize DescriptorHeap twice", m_allocator.IsInitialized());

	m_allocator.Initialize(ADDITIONAL_DESCRIPTOR_HEAP_SIZE);
	CreateHeaps(graphics, m_allocator.GetCapacity());

	m_descriptorIncrementSize = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
}

void DescriptorHeap::RequestMoreSpace(unsigned int space)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to request space before DescriptorHeap was initialized", !m_allocator.IsInitialized());

	m_allocator.RequestMoreSpace(space);
}

void DescriptorHeap::Free(unsigned int descriptorOffset)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to free a descriptor before DescriptorHeap was initialized", !m_allocator.IsInitialized());

	m_allocator.Free(descriptorOffset);
}

DescriptorHeap::DescriptorInfo DescriptorHeap::GetHandle(unsigned int descriptorOffset) const
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to get a handle before DescriptorHeap was initialized", !m_allocator.IsInitialized());
	THROW_INTERNAL_ERROR_IF("Tried to get descriptor handle out of bounds", descriptorOffset >= m_allocator.GetCapacity());

	return BuildDescriptorInfo(descriptorOffset);
}

DescriptorHeap::DescriptorInfo DescriptorHeap::GetNextHandle()
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to get a handle before DescriptorHeap was initialized", !m_allocator.IsInitialized());

	const unsigned int index = m_allocator.Allocate();
	return BuildDescriptorInfo(index);
}

ID3D12DescriptorHeap* DescriptorHeap::Get() const
{
	return pDescriptorHeap.Get();
}

unsigned int DescriptorHeap::GetCapacity() const noexcept
{
	return m_allocator.GetCapacity();
}

void DescriptorHeap::CreateShaderResourceView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc) const
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to create SRV before DescriptorHeap was initialized", !m_allocator.IsInitialized());
	THROW_INTERNAL_ERROR_IF("Tried to create SRV out of bounds", descriptorOffset >= m_allocator.GetCapacity());

	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();
	const D3D12_CPU_DESCRIPTOR_HANDLE masterCpuHandle = BuildDescriptorInfo(descriptorOffset).descriptorCpuHandle;

	THROW_INFO_ERROR(device->CreateShaderResourceView(resource, desc, masterCpuHandle));
	THROW_INFO_ERROR(device->CopyDescriptorsSimple(1, GetVisibleCpuHandle(descriptorOffset), masterCpuHandle, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV));
}

void DescriptorHeap::CreateUnorderedAccessView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, ID3D12Resource* counterResource, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc) const
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to create UAV before DescriptorHeap was initialized", !m_allocator.IsInitialized());
	THROW_INTERNAL_ERROR_IF("Tried to create UAV out of bounds", descriptorOffset >= m_allocator.GetCapacity());

	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();
	const D3D12_CPU_DESCRIPTOR_HANDLE masterCpuHandle = BuildDescriptorInfo(descriptorOffset).descriptorCpuHandle;

	THROW_INFO_ERROR(device->CreateUnorderedAccessView(resource, counterResource, desc, masterCpuHandle));
	THROW_INFO_ERROR(device->CopyDescriptorsSimple(1, GetVisibleCpuHandle(descriptorOffset), masterCpuHandle, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV));
}

void DescriptorHeap::Update(Graphics& graphics)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to update DescriptorHeap before it was initialized", !m_allocator.IsInitialized());

	if (!m_allocator.NeedsGrowth())
		return;

	const unsigned int newCapacity = m_allocator.ComputeNewCapacity(ADDITIONAL_DESCRIPTOR_HEAP_SIZE);
	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	auto pOldMasterHeap = std::move(pMasterHeap);
	auto pOldDescriptorHeap = std::move(pDescriptorHeap);

	CreateHeaps(graphics, newCapacity);

	const D3D12_CPU_DESCRIPTOR_HANDLE oldMasterStart = pOldMasterHeap->GetCPUDescriptorHandleForHeapStart();
	const D3D12_CPU_DESCRIPTOR_HANDLE newMasterStart = pMasterHeap->GetCPUDescriptorHandleForHeapStart();
	const D3D12_CPU_DESCRIPTOR_HANDLE newVisibleStart = pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();

	m_allocator.ForEachLiveRange([&](unsigned int startIndex, unsigned int count)
	{
		const SIZE_T offset = static_cast<SIZE_T>(m_descriptorIncrementSize) * startIndex;

		D3D12_CPU_DESCRIPTOR_HANDLE srcMaster = oldMasterStart;
		srcMaster.ptr += offset;

		D3D12_CPU_DESCRIPTOR_HANDLE dstMaster = newMasterStart;
		dstMaster.ptr += offset;

		D3D12_CPU_DESCRIPTOR_HANDLE dstVisible = newVisibleStart;
		dstVisible.ptr += offset;

		THROW_INFO_ERROR(device->CopyDescriptorsSimple(
			count,
			dstMaster,
			srcMaster,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
		));

		THROW_INFO_ERROR(device->CopyDescriptorsSimple(
			count,
			dstVisible,
			dstMaster,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
		));
	});

	m_allocator.GrowTo(newCapacity);

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pOldMasterHeap));
	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pOldDescriptorHeap));
}

DescriptorHeap::DescriptorInfo DescriptorHeap::BuildDescriptorInfo(unsigned int index) const
{
	SIZE_T resourceOffset = static_cast<SIZE_T>(m_descriptorIncrementSize) * index;

	DescriptorInfo descriptorInfo = {};
	descriptorInfo.descriptorCpuHandle = pMasterHeap->GetCPUDescriptorHandleForHeapStart();
	descriptorInfo.descriptorCpuHandle.ptr += resourceOffset;
	descriptorInfo.descriptorHeapGpuHandle = pDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	descriptorInfo.descriptorHeapGpuHandle.ptr += resourceOffset;
	descriptorInfo.offsetInDescriptorFromStart = index;
	return descriptorInfo;
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::GetVisibleCpuHandle(unsigned int index) const
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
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