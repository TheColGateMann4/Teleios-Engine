#include "ImguiManager.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/Graphics.h"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

void SrvDescriptorAllocFn(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu_desc_handle, D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu_desc_handle)
{
	ImguiManager* pImguiManager = static_cast<ImguiManager*>(info->UserData);
	pImguiManager->AllocateDescriptor(out_cpu_desc_handle, out_gpu_desc_handle);
}

void SrvDescriptorFreeFn(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu_desc_handle, D3D12_GPU_DESCRIPTOR_HANDLE gpu_desc_handle)
{
	ImguiManager* pImguiManager = static_cast<ImguiManager*>(info->UserData);
	pImguiManager->FreeDescriptor(cpu_desc_handle);
}

ImguiManager::ImguiManager(Graphics& graphics, HWND hWnd)
{
	HRESULT hr;

	// creating dedicated shader-visible descriptor heap for imgui
	{
		D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
		descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		descriptorHeapDesc.NumDescriptors = m_descriptorHeapSize;
		descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		descriptorHeapDesc.NodeMask = 0;

		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&m_pSrvDescriptorHeap)));

		m_descriptorIncrementSize = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		m_allocator.Initialize(m_descriptorHeapSize);
	}

	// imgui initialization stuff
	{
		IMGUI_CHECKVERSION();

		ImGui::CreateContext();
	}

	// setting style for our imgui layer
	ImGui::StyleColorsDark();

	THROW_INTERNAL_ERROR_IF("Failed to initialize imgui win32 backend", !ImGui_ImplWin32_Init(hWnd));

	ImGui_ImplDX12_InitInfo initInfo = {};
	initInfo.Device = graphics.GetDeviceResources().GetDevice();
	initInfo.CommandQueue = graphics.GetDeviceResources().GetCommandQueue();
	initInfo.NumFramesInFlight = graphics.GetBufferCount();
	initInfo.RTVFormat = graphics.GetBackBuffer()->GetFormat();
	initInfo.DSVFormat = graphics.GetDepthStencil()->GetFormat();
	initInfo.UserData = this;
	initInfo.SrvDescriptorHeap = m_pSrvDescriptorHeap.Get();
	initInfo.SrvDescriptorAllocFn = SrvDescriptorAllocFn;
	initInfo.SrvDescriptorFreeFn = SrvDescriptorFreeFn;

	THROW_INTERNAL_ERROR_IF("Failed to initialize imgui directx12 backend", !ImGui_ImplDX12_Init(&initInfo));
}

ImguiManager::~ImguiManager()
{
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
}

void ImguiManager::BeginFrame(Graphics& graphics)
{
#ifdef _DEBUG
	InfoQueue* infoQueue = graphics.GetInfoQueue();

	// muting warnings or messages that imgui will generate since it is not on time with DX12 previews
	infoQueue->SetMuteInfoMessages(true);
#endif

	{
		THROW_INFO_ERROR(ImGui_ImplDX12_NewFrame());
		THROW_INFO_ERROR(ImGui_ImplWin32_NewFrame());
		THROW_INFO_ERROR(ImGui::NewFrame());
	}

#ifdef _DEBUG
	infoQueue->SetMuteInfoMessages(false);
#endif
}

ID3D12DescriptorHeap* ImguiManager::GetDescriptorHeap() const
{
	return m_pSrvDescriptorHeap.Get();
}

void ImguiManager::AllocateDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle)
{
	THROW_INTERNAL_ERROR_IF("Passed null descriptor handle output pointer", outCpuHandle == nullptr || outGpuHandle == nullptr);

	const unsigned int index = m_allocator.Allocate();
	const SIZE_T offset = static_cast<SIZE_T>(m_descriptorIncrementSize) * index;

	*outCpuHandle = m_pSrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	outCpuHandle->ptr += offset;

	*outGpuHandle = m_pSrvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	outGpuHandle->ptr += offset;
}

void ImguiManager::FreeDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle)
{
	THROW_OBJECT_STATE_ERROR_IF("ImguiManager descriptor allocator is not initialized", !m_allocator.IsInitialized());

	const D3D12_CPU_DESCRIPTOR_HANDLE heapStart = m_pSrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();

	THROW_INTERNAL_ERROR_IF("Descriptor handle is outside ImguiManager heap", cpuHandle.ptr < heapStart.ptr);

	const SIZE_T byteOffset = cpuHandle.ptr - heapStart.ptr;

	THROW_INTERNAL_ERROR_IF("Descriptor handle is not aligned to increment size", byteOffset % m_descriptorIncrementSize != 0);

	const unsigned int index = static_cast<unsigned int>(byteOffset / m_descriptorIncrementSize);
	m_allocator.Free(index);
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT ImguiManager::HandleMessages(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	return ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
}