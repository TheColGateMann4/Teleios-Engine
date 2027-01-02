#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

class Graphics;
struct ImGuiStyle;

class ImguiManager
{
public:
	ImguiManager(Graphics& graphics, HWND hWnd);

	~ImguiManager();

public:
	void BeginFrame(Graphics& graphics);

	static LRESULT HandleMessages(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
	// see ImguiLayer::SetPostedInput
	static void SetPostedInput(bool isPosted);

public: // descriptors of ImGui textures
	ID3D12DescriptorHeap* GetDescriptorHeap() const;

	void AllocateDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE& cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE& gpuHandle);

	void FreeDescriptor(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle);

private:
	// fonts and sizes follow the DPI of the monitor the window is on
	void UpdateDpiScale();

private:
	// ImGui keeps raw handles, so it has its own heap, which never moves
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pDescriptorHeap;
	std::vector<unsigned int> m_freeDescriptors;
	unsigned int m_descriptorIncrementSize = 0;

	HWND m_hWnd = nullptr;
	std::unique_ptr<ImGuiStyle> m_unscaledStyle; // as at 100 %
	float m_dpiScale = 1.0f;
};