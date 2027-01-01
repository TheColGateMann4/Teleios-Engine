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
#include "Graphics/Core/PreparedResources.h"
#include "Graphics/TargetSize.h"
#include "Graphics/Upscaling/TemporalState.h"
#include "Graphics/Upscaling/UpscalingSystem.h"

#include <filesystem>
#include <optional>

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

	// writes the picture of the current frame as PNG when it is finished, before it is presented. Folders are created.
	// The interface is part of the picture unless ImguiLayer is hidden
	void RequestScreenshot(std::filesystem::path path);

	// on by default. Off presents at once, which may tear
	void SetVSync(bool vsync) noexcept;
	bool GetVSync() const noexcept;

	void WaitForGPU();
	void WaitForSubmittedFrames(); // for all command lists which were executed, can be called while one is recorded
	void WaitForGPUIfNeeded(); // sets fence value for frame pushed to gpu, and waits for next buffer to be free to start drawing

	void FinishInitialization();

	// recreates everything of the size of the window. Call it between frames.
	// With a scene size the scene stays upscaled, otherwise it is drawn at the size of the window again
	void Resize(unsigned int width, unsigned int height, std::optional<DirectX::XMUINT2> upscaledSceneSize = {});

	// the size the scene is drawn at. Upscaled scenes have targets of their own at the size of the window,
	// also when both sizes are equal. Call it between frames
	void SetSceneSize(unsigned int width, unsigned int height, bool upscaled);

private:
	void PresentFrame(Graphics& graphics);
	void ReleaseForResize(); // waits until the GPU uses nothing anymore
	void RecreateSceneTargets();
	void CleanupResources();
	void SaveScreenshot();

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
	PreparedResources& GetPreparedResources(); // can be used by every thread
	std::shared_ptr<SwapChainRenderTarget> GetSwapChainBuffer();
	std::shared_ptr<BackBufferRenderTarget> GetBackBuffer();
	std::shared_ptr<DepthStencilViewMultiResource> GetDepthStencil();

	// the scene after upscaling and its depth, the two above when the scene isn't upscaled
	std::shared_ptr<BackBufferRenderTarget> GetOutputBuffer();
	std::shared_ptr<DepthStencilViewMultiResource> GetOutputDepthStencil();

#ifdef _DEBUG
	InfoQueue* GetInfoQueue();
#endif

	unsigned int GetWidth() const noexcept;
	unsigned int GetHeight() const noexcept;

	unsigned int GetRenderWidth() const noexcept;
	unsigned int GetRenderHeight() const noexcept;
	DirectX::XMUINT2 GetSize(TargetSize targetSize) const noexcept;
	bool IsUpscaled() const noexcept;

	// of the upscaled scene, written before the scene is updated
	TemporalState& GetTemporalState() noexcept;

	UpscalingSystem& GetUpscaling() noexcept;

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
	PreparedResources preparedResources;
	TemporalState temporalState;
	UpscalingSystem upscaling;

private:
#ifdef _DEBUG
	std::unique_ptr<InfoQueue> m_infoQueue;
#endif	
	std::unique_ptr<ImguiManager> m_imguiManager;
	std::vector<Fence> m_graphicFences;

	std::shared_ptr<SwapChainRenderTarget> m_swapChainBuffer;
	std::shared_ptr<BackBufferRenderTarget> m_backBuffer;
	std::shared_ptr<DepthStencilViewMultiResource> m_depthStencilView;

	// only while upscaled
	std::shared_ptr<BackBufferRenderTarget> m_outputBuffer;
	std::shared_ptr<DepthStencilViewMultiResource> m_outputDepthStencilView;

	std::filesystem::path m_screenshotPath; // empty without a request

private:
	unsigned int m_width = 0;
	unsigned int m_height = 0;
	unsigned int m_renderWidth = 0;
	unsigned int m_renderHeight = 0;
	bool m_upscaled = false;
	bool m_vsync = true;

	const unsigned int swapChainBufferCount = 2;
	unsigned int m_currentBufferIndex = 0;

	HWND m_windowHwnd;
};