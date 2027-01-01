#include "Graphics.h"
#include "Macros/ErrorMacros.h"

#include "Graphics/Core/Pix.h"
#include "ResourceList.h"
#include "Includes/DirectXIncludes.h"

#include <DirectXTex.h>

extern "C"
{
	__declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_PREVIEW_SDK_VERSION;

	__declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

Graphics::Graphics(HWND hWnd, DXGI_FORMAT renderTargetFormat)
	:
	m_windowHwnd(hWnd)
{
	THROW_OBJECT_STATE_ERROR_IF("Given format is not valid swap chain buffer", !CheckValidRenderTargetFormat(renderTargetFormat));

	// Initializing pipeline components
	{
		HRESULT hr;

		deviceResources.InitializeEntryResources();

#ifdef _DEBUG
		// creating info queue
		{
			m_infoQueue = std::make_unique<InfoQueue>(*this);
		}
#endif

		deviceResources.InitializeGraphicsResources(*this, hWnd, renderTargetFormat, swapChainBufferCount);

		// Initializing swapchain holding RenderTarget class
		{
			std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> bufferList(swapChainBufferCount);

			for (unsigned int bufferIndex = 0; bufferIndex < swapChainBufferCount; bufferIndex++)
				THROW_ERROR_AT_GFX_INIT(deviceResources.GetSwapChain()->GetBuffer(bufferIndex, IID_PPV_ARGS(&bufferList.at(bufferIndex))));

			// getting width and height out of gotten resource
			{
				D3D12_RESOURCE_DESC renderTargetDesc = bufferList.front()->GetDesc();

				m_width = renderTargetDesc.Width;
				m_height = renderTargetDesc.Height;

				m_renderWidth = m_width;
				m_renderHeight = m_height;
			}

			m_swapChainBuffer = std::make_shared<SwapChainRenderTarget>(*this, renderTargetFormat, bufferList);
		}

		// intializing back buffers
		m_backBuffer = std::make_shared<BackBufferRenderTarget>(*this, sceneColorFormat);


		// initializing depth stencil view
		m_depthStencilView = std::make_shared<DepthStencilViewMultiResource>(*this);

		// initializing graphic fence for each frame buffer
		for (unsigned int bufferIndex = 0; bufferIndex < swapChainBufferCount; bufferIndex++)
			m_graphicFences.push_back(Fence(*this));
	}

	descriptorHeap.Initialize(*this);
	constantBufferHeap.Initialize(*this);
	bufferHeap.Initialize(*this);
	renderer.Initialize(*this);
	profiler.Initialize(*this);
}

Graphics::~Graphics()
{
	// this also runs while an exception of the frame is unwinding, a second one would end in abort
	// and hide the first
	try
	{
		WaitForGPU();
	}
	catch (const ErrorHandler::Exception&)
	{

	}

	upscaling.Shutdown(); // before the device goes
}

unsigned int Graphics::GetCurrentBufferIndex() const
{
	return m_currentBufferIndex;
}

unsigned int Graphics::GetPreviousBufferIndex() const
{
	return (m_currentBufferIndex == 0) ? GetBufferCount() - 1 : m_currentBufferIndex - 1;
}

unsigned int Graphics::GetNextBufferIndex() const
{
	return (m_currentBufferIndex >= GetBufferCount() - 1) ? 0 : m_currentBufferIndex + 1;
}

unsigned int Graphics::GetBufferCount() const
{
	return swapChainBufferCount;
}

void Graphics::BeginFrame()
{
	m_currentBufferIndex = GetCurrentBufferIndexFromSwapchain();

	uploadRing.BeginFrame(*this);

	m_imguiManager->BeginFrame(*this);

	// For now since we don't have proper synchronization system
	// We need to push copy events during runtime
	renderer.GetPipeline().BeginRender(*this);

	{
		CommandList* commandList = renderer.GetPipeline().GetGraphicCommandList();

		profiler.GetGPUProfiler().BeginFrame(*this, commandList);

		// uploads are recorded during the whole update, this step is ended by Renderer::Draw
		profiler.GetGPUProfiler().BeginStep(*this, commandList, "Uploads and copies");
	}

	graphicsBufferAllocatorManager.Update(*this);
}

void Graphics::FinishFrame()
{
	CPUProfiler& cpuProfiler = profiler.GetCPUProfiler();

	if (!m_screenshotPath.empty())
		SaveScreenshot();

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Present", true);

		START_CPU_EVENT(PIX_COLOR(0, 255, 255), "Present");

		PresentFrame(*this);

		END_CPU_EVENT();
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Cleanup");

		START_CPU_EVENT(PIX_COLOR(0, 255, 255), "Cleanup");

		CleanupResources();

		ResourceList::ClearUnusedResources(*this);

		END_CPU_EVENT();
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Wait for GPU", true);

		WaitForGPUIfNeeded();
	}
}

void Graphics::Render(Scene& scene)
{
	// what was pushed since the last update of the scene has to be copied before it is drawn
	graphicsBufferAllocatorManager.Update(*this);

	renderer.Draw(*this, scene);
}

void Graphics::RequestScreenshot(std::filesystem::path path)
{
	m_screenshotPath = std::move(path);
}

// the frame was executed and left the buffer in the present state
void Graphics::SaveScreenshot()
{
	HRESULT hr;

	const std::filesystem::path path = std::exchange(m_screenshotPath, {});

	// WIC needs COM. It stays initialized, since DirectXTex keeps its factory
	static const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	if (comResult != RPC_E_CHANGED_MODE)
		THROW_ERROR_AT_GFX_INIT(comResult == S_FALSE ? S_OK : comResult);

	Microsoft::WRL::ComPtr<ID3D12Resource> pBuffer;
	THROW_ERROR_AT_GFX_INIT(deviceResources.GetSwapChain()->GetBuffer(GetCurrentBufferIndexFromSwapchain(), IID_PPV_ARGS(&pBuffer)));

	// copies with a command list of its own and waits for it
	DirectX::ScratchImage image;
	THROW_ERROR_AT_GFX_INIT(DirectX::CaptureTexture(deviceResources.GetCommandQueue(), pBuffer.Get(), false, image, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT));

	const DirectX::Image& picture = *image.GetImage(0, 0, 0);

	// alpha of the swap chain means nothing, the file would be transparent where it is 0
	if (DirectX::BitsPerPixel(picture.format) == 32 && DirectX::HasAlpha(picture.format))
		for (size_t y = 0; y < picture.height; y++)
			for (size_t x = 0; x < picture.width; x++)
				picture.pixels[y * picture.rowPitch + x * 4 + 3] = 0xFF;

	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path());

	THROW_ERROR_AT_GFX_INIT(DirectX::SaveToWICFile(picture, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str()));
}

void Graphics::SetVSync(bool vsync) noexcept
{
	m_vsync = vsync;
}

bool Graphics::GetVSync() const noexcept
{
	return m_vsync;
}

void Graphics::PresentFrame(Graphics& graphics)
{
	HRESULT hr;

	Fence* pPreviousFrameFence = &m_graphicFences.at(GetPreviousBufferIndex());

	// forcing this frame on GPU side to wait till previous frame is presented
	if(pPreviousFrameFence->GetValue() != 0)
		THROW_INFO_ERROR(GetDeviceResources().GetCommandQueue()->Wait(pPreviousFrameFence->Get(), pPreviousFrameFence->GetValue()));

	const UINT syncInterval = m_vsync ? 1 : 0;
	const UINT presentFlags = !m_vsync && GetDeviceResources().IsTearingSupported() ? DXGI_PRESENT_ALLOW_TEARING : 0;

	const HRESULT presentResult = GetDeviceResources().GetSwapChain()->Present(syncInterval, presentFlags);

	// a success code: nothing of the window can be seen, for example on a locked screen
	const bool isOccluded = presentResult == DXGI_STATUS_OCCLUDED;

	THROW_ERROR_AT_GFX_INIT(isOccluded ? S_OK : presentResult);

	// the swap chain may stay at the same buffer then, so nothing of this frame may be in flight when the next one starts
	if (isOccluded)
	{
		WaitForGPU();

		// nothing waits for the monitor then, so the frame rate would have no limit
		if (m_vsync)
			Sleep(16);
	}
}

void Graphics::WaitForGPU()
{
	m_graphicFences.at(GetCurrentBufferIndex()).WaitForGPU(*this);
}

void Graphics::WaitForSubmittedFrames()
{
	for (Fence& fence : m_graphicFences)
		fence.WaitForValue(*this);
}

void Graphics::WaitForGPUIfNeeded()
{
	m_graphicFences.at(GetCurrentBufferIndex()).SetWaitValue(*this);

	m_graphicFences.at(GetNextBufferIndex()).WaitForValue(*this);
}

void Graphics::FinishInitialization()
{
	//initializing imgui
	m_imguiManager = std::make_unique<ImguiManager>(*this, m_windowHwnd);

	graphicsBufferAllocatorManager.Update(*this);
}

void Graphics::Resize(unsigned int width, unsigned int height, std::optional<DirectX::XMUINT2> upscaledSceneSize)
{
	THROW_INTERNAL_ERROR_IF("Tried to resize to an empty size", width == 0 || height == 0);
	THROW_INTERNAL_ERROR_IF("Tried to set an empty scene size", upscaledSceneSize && (upscaledSceneSize->x == 0 || upscaledSceneSize->y == 0));

	HRESULT hr;

	ReleaseForResize();

	// ResizeBuffers fails while there are references to the buffers
	m_swapChainBuffer->ReleaseBuffers();

	IDXGISwapChain* swapChain = deviceResources.GetSwapChain();

	DXGI_SWAP_CHAIN_DESC swapChainDesc = {};
	THROW_ERROR_AT_GFX_INIT(swapChain->GetDesc(&swapChainDesc));

	THROW_ERROR_AT_GFX_INIT(swapChain->ResizeBuffers(swapChainBufferCount, width, height, swapChainDesc.BufferDesc.Format, swapChainDesc.Flags));

	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> bufferList(swapChainBufferCount);

	for (unsigned int bufferIndex = 0; bufferIndex < swapChainBufferCount; bufferIndex++)
		THROW_ERROR_AT_GFX_INIT(swapChain->GetBuffer(bufferIndex, IID_PPV_ARGS(&bufferList.at(bufferIndex))));

	m_width = width;
	m_height = height;
	m_renderWidth = upscaledSceneSize ? upscaledSceneSize->x : width;
	m_renderHeight = upscaledSceneSize ? upscaledSceneSize->y : height;
	m_upscaled = upscaledSceneSize.has_value();

	m_swapChainBuffer->SetBuffers(*this, bufferList);
	RecreateSceneTargets();

	m_currentBufferIndex = GetCurrentBufferIndexFromSwapchain();
}

void Graphics::SetSceneSize(unsigned int width, unsigned int height, bool upscaled)
{
	THROW_INTERNAL_ERROR_IF("Tried to set an empty scene size", width == 0 || height == 0);
	THROW_INTERNAL_ERROR_IF("Scene which isn't upscaled has to be of the size of the window", !upscaled && (width != m_width || height != m_height));

	if (width == m_renderWidth && height == m_renderHeight && upscaled == m_upscaled)
		return;

	ReleaseForResize();

	m_renderWidth = width;
	m_renderHeight = height;
	m_upscaled = upscaled;

	RecreateSceneTargets();
}

void Graphics::ReleaseForResize()
{
	// nothing may use the old resources anymore
	for (Fence& fence : m_graphicFences)
		fence.WaitForGPU(*this);

	resourceDeleter.ReleaseAll();
}

void Graphics::RecreateSceneTargets()
{
	m_backBuffer->Resize(*this);
	m_depthStencilView->Resize(*this);

	if (!m_upscaled)
	{
		// passes which still hold them let go in OnResize below
		m_outputBuffer.reset();
		m_outputDepthStencilView.reset();
	}
	else if (!m_outputBuffer)
	{
		// upscalers write it as an unordered access view
		m_outputBuffer = std::make_shared<BackBufferRenderTarget>(*this, sceneColorFormat, DirectX::XMUINT2{}, TargetSize::Output, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
		m_outputDepthStencilView = std::make_shared<DepthStencilViewMultiResource>(*this, DirectX::XMFLOAT2{}, TargetSize::Output);
	}
	else
	{
		m_outputBuffer->Resize(*this);
		m_outputDepthStencilView->Resize(*this);
	}

	renderer.OnResize(*this);
}

void Graphics::CleanupResources()
{
	resourceDeleter.Update(*this);
}

Fence* Graphics::GetFence(unsigned int frameIndex)
{
	THROW_INTERNAL_ERROR_IF("Tried to access Fence out of bounds", frameIndex > GetBufferCount() - 1);

	return &m_graphicFences.at(frameIndex);
}

GraphicsBufferAllocatorManager* Graphics::GetGraphicsBufferAllocatorManager()
{
	return &graphicsBufferAllocatorManager;
}

Profiler& Graphics::GetProfiler()
{
	return profiler;
}

Renderer& Graphics::GetRenderer()
{
	return renderer;
}

DeviceResources& Graphics::GetDeviceResources()
{
	return deviceResources;
}

ConstantBufferHeap& Graphics::GetConstantBufferHeap()
{
	return constantBufferHeap;
}

BufferHeap& Graphics::GetBufferHeap()
{
	return bufferHeap;
}

DescriptorHeap& Graphics::GetDescriptorHeap()
{
	return descriptorHeap;
}

PreparedResources& Graphics::GetPreparedResources()
{
	return preparedResources;
}

FrameResourceDeleter* Graphics::GetFrameResourceDeleter()
{
	return &resourceDeleter;
}

ImguiManager* Graphics::GetImguiManager()
{
	return m_imguiManager.get();
}

UploadRing& Graphics::GetUploadRing()
{
	return uploadRing;
}

TemporalState& Graphics::GetTemporalState() noexcept
{
	return temporalState;
}

UpscalingSystem& Graphics::GetUpscaling() noexcept
{
	return upscaling;
}

#ifdef _DEBUG
InfoQueue* Graphics::GetInfoQueue()
{
	return m_infoQueue.get();
}
#endif

std::shared_ptr<SwapChainRenderTarget> Graphics::GetSwapChainBuffer()
{
	return m_swapChainBuffer;
}

std::shared_ptr<BackBufferRenderTarget> Graphics::GetBackBuffer()
{
	return m_backBuffer;
}

std::shared_ptr<DepthStencilViewMultiResource> Graphics::GetDepthStencil()
{
	return m_depthStencilView;
}

std::shared_ptr<BackBufferRenderTarget> Graphics::GetOutputBuffer()
{
	return m_upscaled ? m_outputBuffer : m_backBuffer;
}

std::shared_ptr<DepthStencilViewMultiResource> Graphics::GetOutputDepthStencil()
{
	return m_upscaled ? m_outputDepthStencilView : m_depthStencilView;
}

unsigned int Graphics::GetWidth() const noexcept
{
	return m_width;
}

unsigned int Graphics::GetHeight() const noexcept
{
	return m_height;
}

unsigned int Graphics::GetRenderWidth() const noexcept
{
	return m_renderWidth;
}

unsigned int Graphics::GetRenderHeight() const noexcept
{
	return m_renderHeight;
}

DirectX::XMUINT2 Graphics::GetSize(TargetSize targetSize) const noexcept
{
	if (targetSize == TargetSize::Output)
		return { m_width, m_height };

	return { m_renderWidth, m_renderHeight };
}

bool Graphics::IsUpscaled() const noexcept
{
	return m_upscaled;
}


#pragma warning(push)
#pragma warning(disable: 4061) // turning off warnings for default statement handling unhandled values by cases

constexpr bool Graphics::CheckValidRenderTargetFormat(DXGI_FORMAT format)
{
	switch(format)
	{
			// Feature level >= 9.1
		case DXGI_FORMAT_R8G8B8A8_UNORM:
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
		case DXGI_FORMAT_B8G8R8A8_UNORM:
		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
			//Feature level >= 10.0
		case DXGI_FORMAT_R16G16B16A16_FLOAT:
		case DXGI_FORMAT_R10G10B10A2_UNORM:
			//Feature level >= 11.0
		case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM:
			return true;

		default:
			return false;
	}
}

#pragma warning(pop)

unsigned int Graphics::GetCurrentBufferIndexFromSwapchain()
{
	Microsoft::WRL::ComPtr<IDXGISwapChain3> swapChain3;

	GetDeviceResources().GetSwapChain()->QueryInterface(swapChain3.GetAddressOf());

	return swapChain3->GetCurrentBackBufferIndex();
}