#include "BloomPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Scene/Scene.h"

BloomPass::BloomPass(Graphics& graphics)
	:
	FullscreenPass(graphics)
{
	for (unsigned int i = 0; i < BloomMipChain::maxLevels; i++)
	{
		// colours without sign and alpha, half the size of the scene format
		m_targets[i] = std::make_shared<ScaledRenderTarget>(graphics, DXGI_FORMAT_R11G11B10_FLOAT, i + 1, TargetSize::Output);
		// t1 of PostProcessPass, which reads the first one. This pass reads all of them through the descriptor heap
		m_targetViews[i] = std::make_shared<ShaderResourceView>(graphics, m_targets[i]->GetTexture(), 0, 1);
		m_viewPorts[i] = std::make_shared<ViewPort>(graphics, DirectX::XMFLOAT2{ 1.0f, 1.0f });
	}

	m_sceneView = std::make_shared<ShaderResourceViewMultiResource>(graphics, graphics.GetOutputBuffer().get(), 0);

	// the pipeline states take the format from it
	AddRenderTarget(m_targets.front());

	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("sourceIndex");
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("prefilter");
	layout.Add<DynamicConstantBuffer::ElementType::Float2>("sourceTexelSize");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("exposureScale");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("threshold");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("knee");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("scatter");

	layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

	DynamicConstantBuffer::Data bufferData(layout);

	std::shared_ptr<RootSignatureConstants> constants = std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 0} });

	m_pConstants = constants.get();
	m_bindables.push_back(std::move(constants));
}

void BloomPass::Initialize(Graphics& graphics, Scene& scene)
{
	AddCommonBindables(graphics, *m_step);

	m_step->AddBindable(BlendState::GetResource(graphics, {}));
	m_step->AddBindable(Shader::GetResource(graphics, L"PS_BloomDownsample", ShaderType::PixelShader)); // ps
}

void BloomPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// they are read by their index in the heap, so no job does this for them
	m_sceneView->Initialize(graphics);

	for (const auto& targetView : m_targetViews)
		targetView->Initialize(graphics);

	m_upsampleStep = std::make_shared<RenderGraphicsFullscreenStep>(this);
	AddCommonBindables(graphics, *m_upsampleStep);

	{
		BlendRenderTargetOptions renderTargetOptions = {};
		renderTargetOptions.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);

		BlendStateOptions blendStateOptions = {};
		blendStateOptions.SetRenderTargetOptions(renderTargetOptions);

		m_upsampleStep->AddBindable(BlendState::GetResource(graphics, blendStateOptions));
	}

	m_upsampleStep->AddBindable(Shader::GetResource(graphics, L"PS_BloomUpsample", ShaderType::PixelShader)); // ps
	m_upsampleStep->Initialize(graphics, pipeline);

	m_upsampleJob = std::make_shared<RenderGraphicsFullscreenJob>(GraphicsRenderData(RenderJob::JobType::None, m_upsampleStep.get()), this);
	m_upsampleJob->Initialize(graphics, pipeline);
}

void BloomPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const PostProcessSettings& settings = scene.GetPostProcess();

	m_settings = GetPostProcessConstants(settings);
	m_scatter = std::clamp(settings.bloom.scatter, 0.0f, 1.0f);

	if (m_settings.bloomIntensity > 0.0f && !m_allocated)
	{
		// frames in flight may still use the small textures
		graphics.WaitForSubmittedFrames();

		for (const auto& target : m_targets)
			target->Allocate(graphics);

		UpdateViews(graphics);

		m_allocated = true;
	}
}

void BloomPass::OnResize(Graphics& graphics)
{
	for (const auto& target : m_targets)
		target->Resize(graphics);

	UpdateViews(graphics);

	// upscaling switches between the back buffer and a target of its own
	m_sceneView->SetTarget(graphics.GetOutputBuffer().get());
	m_sceneView->RewriteDescriptors(graphics);
}

void BloomPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

std::shared_ptr<ShaderResourceView> BloomPass::GetResultView() const
{
	return m_targetViews.front();
}

void BloomPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_settings.bloomIntensity > 0.0f)
	{
		GraphicsTexture* sceneTexture = graphics.GetOutputBuffer()->GetTexture(graphics);
		commandList->SetResourceState(graphics, sceneTexture, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

		const unsigned int levels = BloomMipChain::GetLevelCount(graphics.GetWidth(), graphics.GetHeight());

		Draw(graphics, commandList, *m_job, 0, m_sceneView->GetOffsetInDescriptor(graphics), { graphics.GetWidth(), graphics.GetHeight() }, true);

		for (unsigned int i = 1; i < levels; i++)
			Draw(graphics, commandList, *m_job, i, m_targetViews[i - 1]->GetOffsetInDescriptor(graphics), m_targets[i - 1]->GetSize(), false);

		for (unsigned int i = levels - 1; i > 0; i--)
			Draw(graphics, commandList, *m_upsampleJob, i - 1, m_targetViews[i]->GetOffsetInDescriptor(graphics), m_targets[i]->GetSize(), false);

		commandList->SetResourceState(graphics, sceneTexture, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}

	// PostProcessPass has it bound, also while it isn't read
	commandList->SetResourceState(graphics, m_targets.front()->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void BloomPass::AddCommonBindables(Graphics& graphics, RenderGraphicsFullscreenStep& step)
{
	// input layout and constants
	for (const auto& bind : m_bindables)
		step.AddBindable(bind);

	step.SetAttributeBufferEntry(m_vertexBufferEntry);
	step.SetIndexBufferEntry(m_indexBufferEntry);
	step.AddBindable(DescriptorHeapBindable::GetResource());
	step.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));
	step.AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	step.AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void BloomPass::UpdateViews(Graphics& graphics)
{
	for (unsigned int i = 0; i < BloomMipChain::maxLevels; i++)
	{
		const DirectX::XMUINT2 size = m_targets[i]->GetSize();

		m_viewPorts[i]->SetRequestedDimensions({ static_cast<float>(size.x), static_cast<float>(size.y) });

		// writes into the slot it already has
		m_targetViews[i]->Initialize(graphics);
	}
}

void BloomPass::Draw(Graphics& graphics, CommandList* commandList, const RenderGraphicsFullscreenJob& job, unsigned int level, unsigned int sourceIndex, DirectX::XMUINT2 sourceSize, bool prefilter)
{
	// the source was the target of the draw before, except for the scene
	if (!prefilter)
	{
		const unsigned int sourceLevel = &job == m_job.get() ? level - 1 : level + 1;

		commandList->SetResourceState(graphics, m_targets[sourceLevel]->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	}

	commandList->SetResourceState(graphics, m_targets[level]->GetTexture(), D3D12_RESOURCE_STATE_RENDER_TARGET);
	commandList->SetRenderTarget(graphics, m_targets[level].get());
	m_viewPorts[level]->BindToCommandList(graphics, commandList);

	DynamicConstantBuffer::Data& data = m_pConstants->GetData();
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("sourceIndex") = sourceIndex;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("prefilter") = prefilter;
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("sourceTexelSize") = { 1.0f / static_cast<float>(sourceSize.x), 1.0f / static_cast<float>(sourceSize.y) };
	*data.Get<DynamicConstantBuffer::ElementType::Float>("exposureScale") = m_settings.exposureScale;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("threshold") = m_settings.bloomThreshold;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("knee") = m_settings.bloomKnee;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("scatter") = m_scatter;
	m_pConstants->SetUpdated(true);

	job.Execute(graphics, commandList);
}
