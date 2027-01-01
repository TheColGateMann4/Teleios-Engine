#include "DebugDrawPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/DebugLineBuffer.h"

#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"

DebugDrawPass::DebugDrawPass(Graphics& graphics)
	:
	m_lineBuffer(std::make_shared<DebugLineBuffer>(graphics))
{
	m_bindableContainer.AddStaticBindable("cameraBuffer");
	m_bindableContainer.AddBindable(m_lineBuffer); // t0

	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Uint>("firstVertex");
		layout.Add<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex");
		layout.Add<DynamicConstantBuffer::ElementType::Float>("depthScale");
		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data data(layout);
		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstVertex") = 0;
		// drawn at the output size, so without the jitter of upscaling
		*data.Get<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex") = SceneLimits::unjitteredCameraSlot;
		*data.Get<DynamicConstantBuffer::ElementType::Float>("depthScale") = 1.0f;

		m_constants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::VertexShader, 0} });
		m_bindableContainer.AddBindable(m_constants);
	}
}

void DebugDrawPass::Initialize(Graphics& graphics, Scene& scene)
{
	{
		BlendRenderTargetOptions renderTargetOptions = {};
		renderTargetOptions.SetSrcBlend(BlendOperationValue::SrcAlpha);
		renderTargetOptions.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);

		BlendStateOptions blendStateOptions = {};
		blendStateOptions.SetRenderTargetOptions(renderTargetOptions);

		m_bindableContainer.AddBindable(BlendState::GetResource(graphics, blendStateOptions));
	}

	RenderPassRasterizerStateOptions rasterizerOptions = {};
	rasterizerOptions.SetAliasedLine(true); // as the debug meshes

	m_bindableContainer.AddBindable(RasterizerState::GetResource(graphics, rasterizerOptions, {}));
	m_bindableContainer.AddBindable(Shader::GetResource(graphics, L"VS_DebugLine", ShaderType::VertexShader));
	m_bindableContainer.AddBindable(Shader::GetResource(graphics, L"PS_DebugLine", ShaderType::PixelShader));
	m_bindableContainer.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE));
	m_bindableContainer.AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output));

	m_bindableContainer.Initialize(graphics, graphics.GetRenderer().GetPipeline());

	{
		RootSignatureParams rootParams = {};

		for (RootSignatureBindable* rootSignatureBindable : m_bindableContainer.GetRootSignatureBindables())
			rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);

		m_rootSignatureLayout = rootParams.GetLayout();
		m_rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
	}

	for (const DebugDepth depth : { DebugDepth::Tested, DebugDepth::AlwaysVisible })
	{
		GraphicsPipelineStateParams params = {};

		for (PipelineStateBindable* pipelineStateBindable : m_bindableContainer.GetPipelineStateBindables())
			pipelineStateBindable->AddPipelineStateParam(graphics, &params);

		DepthStencilStateOptions depthStencilOptions = {};
		// not switched off, as the debug layer warns about a depth format which a state doesn't use
		depthStencilOptions.SetDepthWriteMask(DepthWriteMask::Zero);
		depthStencilOptions.SetDepthComparisonFunction(depth == DebugDepth::Tested ? ComparisonFunction::LessEqual : ComparisonFunction::Always);

		DepthStencilState::GetResource(graphics, depthStencilOptions)->AddPipelineStateParam(graphics, &params);

		params.SetRootSignature(m_rootSignature.get());
		params.SetSampleMask(0xffffffff);
		params.SetSampleDesc(1, 0);
		params.SetNumRenderTargets(1);
		params.SetRenderTargetFormat(0, GetRenderTargets().front().resource->GetFormat());
		params.SetDepthStencilFormat(GetDepthStencilView().resource->GetResource(graphics)->GetFormat());

		m_states[static_cast<size_t>(depth)].pipelineState = GraphicsPipelineState::GetResource(graphics, std::move(params));
	}
}

void DebugDrawPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const DebugDraw& debugDraw = scene.GetDebugDraw();
	const std::span<const DebugVertex> tested = debugDraw.GetVertices(DebugDepth::Tested);
	const std::span<const DebugVertex> alwaysVisible = debugDraw.GetVertices(DebugDepth::AlwaysVisible);

	DrawState& testedState = m_states[static_cast<size_t>(DebugDepth::Tested)];
	DrawState& alwaysState = m_states[static_cast<size_t>(DebugDepth::AlwaysVisible)];

	// lines are moved a little towards the camera, so that those on a surface are not hidden by it. Upscaled depth is
	// jittered and coarser than the picture, which takes more
	*m_constants->GetData().Get<DynamicConstantBuffer::ElementType::Float>("depthScale") = graphics.IsUpscaled() ? 0.996f : 0.999f;

	testedState.firstVertex = 0;
	testedState.vertexCount = static_cast<unsigned int>(tested.size());
	alwaysState.firstVertex = testedState.vertexCount;
	alwaysState.vertexCount = static_cast<unsigned int>(alwaysVisible.size());

	if (!tested.empty() || !alwaysVisible.empty())
		m_lineBuffer->Upload(graphics, tested, alwaysVisible);
}

void DebugDrawPass::OnResize(Graphics& graphics)
{
	SetDepthStencilView(graphics.GetOutputDepthStencil());
}

bool DebugDrawPass::IsActive(const Graphics& graphics) const
{
	return m_states[0].vertexCount != 0 || m_states[1].vertexCount != 0;
}

void DebugDrawPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	commandList->BeginRenderPass(graphics, this);

	for (const DrawState& state : m_states)
	{
		if (state.vertexCount == 0)
			continue;

		*m_constants->GetData().Get<DynamicConstantBuffer::ElementType::Uint>("firstVertex") = state.firstVertex;
		m_constants->SetUpdated(true);

		commandList->SetPipelineState(graphics, state.pipelineState.get());
		commandList->SetGraphicsRootSignature(graphics, m_rootSignature.get());

		m_rootSignatureLayout.BindToCommandList(graphics, commandList);

		for (CommandListBindable* commandListBindable : m_bindableContainer.GetCommandListBindables())
			commandListBindable->BindToCommandList(graphics, commandList);

		commandList->Draw(graphics, state.vertexCount);
	}

	commandList->EndRenderPass(graphics);
}
