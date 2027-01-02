#include "ImguiManager.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/Graphics.h"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

// one for each texture ImGui draws: its fonts, and pictures of an application such as the thumbnails of an editor
constexpr unsigned int imguiDescriptorCount = 256;

namespace
{
	// static as the message function is, and there is one ImGui context
	bool isInputPosted = false;
}

void SrvDescriptorAllocFn(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu_desc_handle, D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu_desc_handle)
{
	static_cast<ImguiManager*>(info->UserData)->AllocateDescriptor(*out_cpu_desc_handle, *out_gpu_desc_handle);
}

void SrvDescriptorFreeFn(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu_desc_handle, D3D12_GPU_DESCRIPTOR_HANDLE gpu_desc_handle)
{
	static_cast<ImguiManager*>(info->UserData)->FreeDescriptor(cpu_desc_handle);
}

ImguiManager::ImguiManager(Graphics& graphics, HWND hWnd)
	:
	m_hWnd(hWnd)
{
	HRESULT hr;

	// imgui initialization stuff
	{
		IMGUI_CHECKVERSION();

		ImGui::CreateContext();
	}

	// setting style for our imgui layer
	ImGui::StyleColorsDark();
	m_unscaledStyle = std::make_unique<ImGuiStyle>(ImGui::GetStyle());

	THROW_INTERNAL_ERROR_IF("Failed to initialize imgui win32 backend", !ImGui_ImplWin32_Init(hWnd));

	// descriptor heap of ImGui
	{
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		heapDesc.NumDescriptors = imguiDescriptorCount;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&pDescriptorHeap)));

		m_descriptorIncrementSize = graphics.GetDeviceResources().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

		for (unsigned int i = imguiDescriptorCount; i > 0; i--)
			m_freeDescriptors.push_back(i - 1);
	}

	ImGui_ImplDX12_InitInfo initInfo = {};
	initInfo.Device = graphics.GetDeviceResources().GetDevice();
	initInfo.CommandQueue = graphics.GetDeviceResources().GetCommandQueue();
	initInfo.NumFramesInFlight = graphics.GetBufferCount();
	initInfo.RTVFormat = graphics.GetSwapChainBuffer()->GetFormat();
	initInfo.DSVFormat = graphics.GetDepthStencil()->GetFormat();
	initInfo.UserData = this;
	initInfo.SrvDescriptorHeap = pDescriptorHeap.Get();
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

ID3D12DescriptorHeap* ImguiManager::GetDescriptorHeap() const
{
	return pDescriptorHeap.Get();
}

void ImguiManager::AllocateDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE& cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE& gpuHandle)
{
	THROW_INTERNAL_ERROR_IF("ImGui ran out of descriptors", m_freeDescriptors.empty());

	const unsigned int index = m_freeDescriptors.back();
	m_freeDescriptors.pop_back();

	cpuHandle = pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	cpuHandle.ptr += static_cast<SIZE_T>(m_descriptorIncrementSize) * index;
	gpuHandle = pDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	gpuHandle.ptr += static_cast<UINT64>(m_descriptorIncrementSize) * index;
}

void ImguiManager::FreeDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle)
{
	const SIZE_T offset = cpuHandle.ptr - pDescriptorHeap->GetCPUDescriptorHandleForHeapStart().ptr;

	m_freeDescriptors.push_back(static_cast<unsigned int>(offset / m_descriptorIncrementSize));
}

void ImguiManager::BeginFrame(Graphics& graphics)
{
#ifdef _DEBUG
	InfoQueue* infoQueue = graphics.GetInfoQueue();

	// muting warnings or messages that imgui will generate since it is not on time with DX12 previews
	infoQueue->SetMuteInfoMessages(true);
#endif

	UpdateDpiScale();

	// what was chosen before ImGui was there, before its first frame loads imgui.ini
	graphics.GetRenderer().GetImguiLayer().ApplySettings();

	{
		THROW_INFO_ERROR(ImGui_ImplDX12_NewFrame());
		THROW_INFO_ERROR(ImGui_ImplWin32_NewFrame());
		THROW_INFO_ERROR(ImGui::NewFrame());
	}

#ifdef _DEBUG
	infoQueue->SetMuteInfoMessages(false);
#endif
}

void ImguiManager::UpdateDpiScale()
{
	const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(m_hWnd);

	if (dpiScale == m_dpiScale)
		return;

	// scaled from the unscaled style, since sizes which are scaled again and again lose precision
	ImGuiStyle style = *m_unscaledStyle;
	style.FontSizeBase = ImGui::GetStyle().FontSizeBase; // chosen by ImGui in the first frame
	style.ScaleAllSizes(dpiScale);
	style.FontScaleDpi = dpiScale;

	ImGui::GetStyle() = style;
	m_dpiScale = dpiScale;
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT ImguiManager::HandleMessages(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	// Windows answers the mouse tracking of ImGui with a leave at once when the real cursor is elsewhere, which would
	// throw away a posted position. While it is tracked the backend also doesn't ask for the real cursor
	if (isInputPosted && (msg == WM_MOUSELEAVE || msg == WM_NCMOUSELEAVE))
		return 0;

	if (isInputPosted && ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_NCMOUSEMOVE))
	{
		// of the real mouse
		if (msg == WM_NCMOUSEMOVE || (wParam & ImguiLayer::postedMouseMark) == 0)
			return 0;

		wParam &= ~ImguiLayer::postedMouseMark;
	}

	return ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
}

void ImguiManager::SetPostedInput(bool isPosted)
{
	isInputPosted = isPosted;
}