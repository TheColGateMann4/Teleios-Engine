#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/Core/DescriptorAllocator.h"

class Graphics;

class DescriptorHeap
{
public:
	struct DescriptorInfo
	{
		D3D12_CPU_DESCRIPTOR_HANDLE descriptorCpuHandle;
		D3D12_GPU_DESCRIPTOR_HANDLE descriptorHeapGpuHandle;
		UINT offsetInDescriptorFromStart;
	};

public:
	void Initialize(Graphics& graphics);

	void RequestMoreSpace(unsigned int space = 1);

	void Free(unsigned int descriptorOffset);

	DescriptorInfo GetHandle(unsigned int descriptorOffset = 0) const;

	DescriptorInfo GetNextHandle();

	ID3D12DescriptorHeap* Get() const;

	unsigned int GetCapacity() const noexcept;

	void CreateShaderResourceView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc) const;
	void CreateUnorderedAccessView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, ID3D12Resource* counterResource, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc) const;

	void Update(Graphics& graphics);

private:
	DescriptorInfo BuildDescriptorInfo(unsigned int index) const;
	D3D12_CPU_DESCRIPTOR_HANDLE GetVisibleCpuHandle(unsigned int index) const;

	void CreateHeaps(Graphics& graphics, unsigned int numDescriptors);

private:
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pMasterHeap;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pDescriptorHeap;

	DescriptorAllocator m_allocator;
	unsigned int m_descriptorIncrementSize = 0;
};