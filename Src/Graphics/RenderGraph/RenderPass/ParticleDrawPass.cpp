#include "ParticleDrawPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/RenderGraph/ParticleRenderData.h"

ParticleDrawPass::ParticleDrawPass(std::shared_ptr<ParticleRenderData> renderData)
	:
	m_renderData(std::move(renderData))
{
	// the resources of Lighting.hlsli, shadow maps are added by the render graph
	m_bindableContainer.AddStaticBindable("sceneLighting");
	m_bindableContainer.AddStaticBindable("lightBuffer");
	m_bindableContainer.AddStaticBindable("spotLightBuffer");
}

void ParticleDrawPass::Initialize(Graphics& graphics, Scene& scene)
{
	m_bindableContainer.Initialize(graphics, graphics.GetRenderer().GetPipeline());

	for (DescriptorBindable* descriptorBindable : m_bindableContainer.GetDescriptorBindables())
		descriptorBindable->Initialize(graphics);

	{
		RootSignatureParams rootParams = {};

		for (RootSignatureBindable* rootSignatureBindable : m_bindableContainer.GetRootSignatureBindables())
			rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);

		m_rootSignatureLayout = rootParams.GetLayout();
		m_rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
	}

	{
		GraphicsPipelineStateParams params = {};

		for (PipelineStateBindable* pipelineStateBindable : m_bindableContainer.GetPipelineStateBindables())
			pipelineStateBindable->AddPipelineStateParam(graphics, &params);

		params.SetRootSignature(m_rootSignature.get());
		params.SetSampleMask(0xffffffff);
		params.SetSampleDesc(1, 0);
		params.SetNumRenderTargets(static_cast<UINT>(GetRenderTargets().size()));

		for (UINT i = 0; i < GetRenderTargets().size(); i++)
			params.SetRenderTargetFormat(i, GetRenderTargets().at(i).resource->GetFormat());

		const DepthStencilData depthStencil = GetDepthStencilView();
		params.SetDepthStencilFormat(depthStencil.resource ? depthStencil.resource->GetFormat() : DXGI_FORMAT_UNKNOWN);

		m_pipelineState = GraphicsPipelineState::GetResource(graphics, std::move(params));
	}
}

void ParticleDrawPass::AddBindable(std::shared_ptr<Bindable> bindable)
{
	m_bindableContainer.AddBindable(std::move(bindable));
}

void ParticleDrawPass::Bind(Graphics& graphics, CommandList* commandList)
{
	commandList->SetPipelineState(graphics, m_pipelineState.get());
	commandList->SetGraphicsRootSignature(graphics, m_rootSignature.get());

	m_rootSignatureLayout.BindToCommandList(graphics, commandList);

	for (CommandListBindable* commandListBindable : m_bindableContainer.GetCommandListBindables())
		commandListBindable->BindToCommandList(graphics, commandList);
}
