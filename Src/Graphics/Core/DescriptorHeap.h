#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Graphics/Core/DescriptorAllocator.h"

class Graphics;

// every descriptor is written to a CPU only master heap and to the shader visible heap.
// The master heap is the source of copies when the heaps grow
class DescriptorHeap
{
public:
	struct DescriptorInfo
	{
		D3D12_CPU_DESCRIPTOR_HANDLE descriptorCpuHandle; // in the master heap, write through the Create methods
		D3D12_GPU_DESCRIPTOR_HANDLE descriptorHeapGpuHandle;
		UINT offsetInDescriptorFromStart;
	};

public:
	void Initialize(Graphics& graphics); // allocates 4096 entries at the start

	void RequestMoreSpace(unsigned int space = 1);

	void Free(unsigned int descriptorOffset);

	// frees the slot when the last copy goes, which has to be after the GPU has read it. Does nothing once the heap is gone
	std::shared_ptr<void> MakeOwner(unsigned int descriptorOffset);

	DescriptorInfo GetHandle(unsigned int descriptorOffset = 0) const;

	DescriptorInfo GetNextHandle();

	void CreateShaderResourceView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc);

	void CreateUnorderedAccessView(Graphics& graphics, unsigned int descriptorOffset, ID3D12Resource* resource, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc);
	
	ID3D12DescriptorHeap* Get() const;

	// grows the heaps, when needed. Changes all handles, so nothing may be bound from the heap at the time
	void Update(Graphics& graphics);

private:
	DescriptorInfo BuildDescriptorInfo(unsigned int index) const;

	D3D12_CPU_DESCRIPTOR_HANDLE GetCpuHandle(ID3D12DescriptorHeap* heap, unsigned int index) const;

	void CreateHeaps(Graphics& graphics, unsigned int numDescriptors);

private:
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pMasterHeap;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pDescriptorHeap;

	DescriptorAllocator m_allocator;
	unsigned int m_descriptorIncrementSize = 0;
	bool m_initialized = false;
	std::shared_ptr<void> m_lifetime = std::make_shared<char>(); // tells owners of slots that the heap is still there
};
