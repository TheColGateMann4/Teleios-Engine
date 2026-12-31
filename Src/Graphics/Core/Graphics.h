#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include "Graphics/Core/Fence.h"
#include "Error/InfoQueue.h"
#include "RootSignature.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Bindables/DepthStencilView.h"
#include "Graphics/Imgui/ImguiManager.h"
#include "FrameResourceDeleter.h"
#include "Graphics/Core/DescriptorHeap.h"
#include "ConstantBufferHeap.h"
#include "Graphics/Core/DeviceResources.h"
#include "Graphics/Core/Renderer.h"
#include "Graphics/Profiler/Profiler.h"
#include "Graphics/Core/GraphicsBufferAllocatorManager.h"
#include "Graphics/Core/UploadRing.h"

class Graphics
{
public:
	Graphics(HWND hWnd, DXGI_FORMAT renderTargetFormat);

	Graphics(const Graphics&) = delete;
	
	~Graphics();

public:
	unsigned int GetCurrentBufferIndex() const;
	unsigned int GetPreviousBufferIndex() const;
	unsigned int GetNextBufferIndex() const;
	unsigned int GetBufferCount() const;

	// of the targets which the scene is drawn into, linear and not limited to 1
	static constexpr DXGI_FORMAT sceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

	void BeginFrame();
	void FinishFrame();
	void Render(Scene& scene);

	void WaitForGPU();
	void WaitForSubmittedFrames(); // for all command lists which were executed, can be called while one is recorded
	void WaitForGPUIfNeeded(); // sets fence value for frame pushed to gpu, and waits for next buffer to be free to start drawing

	void FinishInitialization();

	// recreates everything of the size of the window. Call it between frames
	void Resize(unsigned int width, unsigned int height);

private:
	void PresentFrame(Graphics& graphics);
	void CleanupResources();

public:
	Fence* GetFence(unsigned int frameIndex);
	GraphicsBufferAllocatorManager* GetGraphicsBufferAllocatorManager();
	Profiler& GetProfiler();
	Renderer& GetRenderer();
	DeviceResources& GetDeviceResources();
	ConstantBufferHeap& GetConstantBufferHeap();
	BufferHeap& GetBufferHeap();
	DescriptorHeap& GetDescriptorHeap();
	FrameResourceDeleter* GetFrameResourceDeleter();
	ImguiManager* GetImguiManager();
	UploadRing& GetUploadRing();
	std::shared_ptr<SwapChainRenderTarget> GetSwapChainBuffer();
	std::shared_ptr<BackBufferRenderTarget> GetBackBuffer();
	std::shared_ptr<DepthStencilViewMultiResource> GetDepthStencil();

#ifdef _DEBUG
	InfoQueue* GetInfoQueue();
#endif

	unsigned int GetWidth() const noexcept;
	unsigned int GetHeight() const noexcept;

private:
	static constexpr bool CheckValidRenderTargetFormat(DXGI_FORMAT format);
	unsigned int GetCurrentBufferIndexFromSwapchain();

private:
	DeviceResources deviceResources;
	ConstantBufferHeap constantBufferHeap;
	BufferHeap bufferHeap;
	DescriptorHeap descriptorHeap;
	FrameResourceDeleter resourceDeleter;
	Renderer renderer;
	Profiler profiler;
	GraphicsBufferAllocatorManager graphicsBufferAllocatorManager;
	UploadRing uploadRing;

private:
#ifdef _DEBUG
	std::unique_ptr<InfoQueue> m_infoQueue;
#endif	
	std::unique_ptr<ImguiManager> m_imguiManager;
	std::vector<Fence> m_graphicFences;

	std::shared_ptr<SwapChainRenderTarget> m_swapChainBuffer;
	std::shared_ptr<BackBufferRenderTarget> m_backBuffer;
	std::shared_ptr<DepthStencilViewMultiResource> m_depthStencilView;

private:
	unsigned int m_width = 0;
	unsigned int m_height = 0;

	const unsigned int swapChainBufferCount = 2;
	unsigned int m_currentBufferIndex = 0;

	HWND m_windowHwnd;
};