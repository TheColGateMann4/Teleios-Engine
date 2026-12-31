#include "UpscalePass.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Resources/GraphicsTexture.h"
#include "Graphics/RenderGraph/PostProcessConstants.h"
#include "Scene/Scene.h"
#include "Macros/ErrorMacros.h"
#include "Error/InfoQueue.h"

UpscalePass::UpscalePass(Graphics& graphics, std::shared_ptr<ScaledRenderTarget> velocity)
	:
	m_velocity(std::move(velocity))
{
	HRESULT hr;

	m_exposure = std::make_unique<GraphicsTexture>(graphics, GraphicsTextureDimensions(1, 1), DXGI_FORMAT_R32_FLOAT, GraphicsResource::CPUAccess::notavailable, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);

	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc = {};
	descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	descriptorHeapDesc.NumDescriptors = 1;
	descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

	THROW_ERROR(graphics.GetDeviceResources().GetDevice()->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&pExposureViewHeap)));
	THROW_INFO_ERROR(graphics.GetDeviceResources().GetDevice()->CreateRenderTargetView(m_exposure->GetResource(), nullptr, pExposureViewHeap->GetCPUDescriptorHandleForHeapStart()));
}

bool UpscalePass::IsActive(const Graphics& graphics) const
{
	return graphics.IsUpscaled();
}

void UpscalePass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

void UpscalePass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	UpscalingSystem& upscaling = graphics.GetUpscaling();
	const UpscalerConfiguration* configuration = upscaling.GetConfiguration();

	if (!configuration)
		return;

	UpscalerInputs inputs;
	inputs.color = graphics.GetBackBuffer()->GetTexture(graphics);
	inputs.depth = graphics.GetDepthStencil()->GetResource(graphics);
	inputs.velocity = m_velocity->GetTexture();
	inputs.output = graphics.GetOutputBuffer()->GetTexture(graphics);
	inputs.jitter = graphics.GetTemporalState().jitter;
	inputs.resetHistory = graphics.GetTemporalState().resetHistory;

	if (configuration->settings.exposure == UpscalerExposure::Scene)
	{
		UpdateExposure(graphics, commandList, GetPostProcessConstants(scene.GetPostProcess()).exposureScale);
		inputs.exposure = m_exposure.get();
	}

	commandList->SetResourceState(graphics, inputs.color, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	commandList->SetAllResourcesStates(graphics, inputs.depth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	commandList->SetResourceState(graphics, inputs.velocity, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	commandList->SetResourceState(graphics, inputs.output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	upscaling.Evaluate(graphics, commandList, inputs);

	commandList->SetResourceState(graphics, inputs.color, D3D12_RESOURCE_STATE_RENDER_TARGET);
	commandList->SetAllResourcesStates(graphics, inputs.depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	commandList->SetResourceState(graphics, inputs.velocity, D3D12_RESOURCE_STATE_RENDER_TARGET);
	commandList->SetResourceState(graphics, inputs.output, D3D12_RESOURCE_STATE_RENDER_TARGET);

	// the upscaler leaves its own state behind
	commandList->ForgetState(graphics);
}

void UpscalePass::UpdateExposure(Graphics& graphics, CommandList* commandList, float exposure)
{
	if (exposure != m_exposureValue)
	{
		m_exposureValue = exposure;

		commandList->SetResourceState(graphics, m_exposure.get(), D3D12_RESOURCE_STATE_RENDER_TARGET);

		const float color[4] = { exposure, 0.0f, 0.0f, 0.0f };

		// the value can be anything, so the texture has no clear value and the debug layer warns about that
#ifdef _DEBUG
		graphics.GetInfoQueue()->SetMuteInfoMessages(true);
#endif

		THROW_INFO_ERROR(commandList->Get()->ClearRenderTargetView(pExposureViewHeap->GetCPUDescriptorHandleForHeapStart(), color, 0, nullptr));

#ifdef _DEBUG
		graphics.GetInfoQueue()->SetMuteInfoMessages(false);
#endif
	}

	commandList->SetResourceState(graphics, m_exposure.get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}
