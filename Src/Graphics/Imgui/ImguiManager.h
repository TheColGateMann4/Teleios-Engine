#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Graphics/Core/DescriptorAllocator.h"

class Graphics;

class ImguiManager
{
public:
	ImguiManager(Graphics& graphics, HWND hWnd);

	~ImguiManager();

public:
	void BeginFrame(Graphics& graphics);

	ID3D12DescriptorHeap* GetDescriptorHeap() const;

	void AllocateDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle);
	void FreeDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle);

	static LRESULT HandleMessages(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:
	static constexpr unsigned int m_descriptorHeapSize = 64;

	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_pSrvDescriptorHeap;
	UINT m_descriptorIncrementSize = 0;
	DescriptorAllocator m_allocator;
};