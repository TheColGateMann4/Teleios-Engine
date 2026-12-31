#include "AmbientOcclusionPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Scene.h"

AmbientOcclusionPass::AmbientOcclusionPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> normalView, std::shared_ptr<ShaderResourceViewMultiResource> depthView)
	:
	FullscreenPass(graphics),
	m_normalView(std::move(normalView)),
	m_depthView(std::move(depthView))
{
	for (unsigned int i = 0; i < m_targets.size(); i++)
	{
		m_targets[i] = std::make_shared<ScaledRenderTarget>(graphics, DXGI_FORMAT_R16G16_FLOAT, 1);
		// t5 of LightningPass, which reads the first one. The blur reads them through the descriptor heap
		m_targetViews[i] = std::make_shared<ShaderResourceView>(graphics, m_targets[i]->GetTexture(), 0, 5);
	}

	m_halfViewPort = std::make_shared<ViewPort>(graphics, DirectX::XMFLOAT2{ 1.0f, 1.0f });

	// the pipeline states take the format from it
	AddRenderTarget(m_targets.front());

	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("sourceIndex");
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("padding");
	layout.Add<DynamicConstantBuffer::ElementType::Float2>("direction");
	layout.Add<DynamicConstantBuffer::ElementType::Float2>("inverseProjectionScale");
	layout.Add<DynamicConstantBuffer::ElementType::Float2>("depthValues");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("radius");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("intensity");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("power");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("fadeDistance");

	layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

	DynamicConstantBuffer::Data bufferData(layout);

	std::shared_ptr<RootSignatureConstants> constants = std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 0} });

	m_pConstants = constants.get();
	m_bindables.push_back(std::move(constants));
}

void AmbientOcclusionPass::Initialize(Graphics& graphics, Scene& scene)
{
	AddCommonBindables(graphics, *m_step);

	m_step->AddBindable(m_normalView); // t2
	m_step->AddBindable(m_depthView); // t3
	m_step->AddBindable(Shader::GetResource(graphics, L"PS_AmbientOcclusion", ShaderType::PixelShader)); // ps
}

void AmbientOcclusionPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// they are read by their index in the heap, so no job does this for them
	for (const auto& targetView : m_targetViews)
		targetView->Initialize(graphics);

	m_blurStep = std::make_shared<RenderGraphicsFullscreenStep>(this);
	AddCommonBindables(graphics, *m_blurStep);
	m_blurStep->AddBindable(DescriptorHeapBindable::GetResource());
	m_blurStep->AddBindable(Shader::GetResource(graphics, L"PS_AmbientOcclusionBlur", ShaderType::PixelShader)); // ps
	m_blurStep->Initialize(graphics, pipeline);

	m_blurJob = std::make_shared<RenderGraphicsFullscreenJob>(GraphicsRenderData(RenderJob::JobType::None, m_blurStep.get()), this);
	m_blurJob->Initialize(graphics, pipeline);
}

void AmbientOcclusionPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	m_settings = GetAmbientOcclusionConstants(scene.GetPostProcess().ambientOcclusion);
	DirectX::XMStoreFloat4x4(&m_projection, scene.GetActiveCameraComponent().projection);

	if (m_settings.active == m_allocated)
		return;

	// frames in flight may still use the textures
	graphics.WaitForSubmittedFrames();

	for (const auto& target : m_targets)
		m_settings.active ? target->Allocate(graphics) : target->Release(graphics);

	UpdateViews(graphics);

	m_allocated = m_settings.active;
}

void AmbientOcclusionPass::OnResize(Graphics& graphics)
{
	for (const auto& target : m_targets)
		target->Resize(graphics);

	UpdateViews(graphics);
}

void AmbientOcclusionPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

std::shared_ptr<ShaderResourceView> AmbientOcclusionPass::GetResultView() const
{
	return m_targetViews.front();
}

void AmbientOcclusionPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_allocated)
	{
		// the passes which test depth make it a depth target again
		commandList->SetResourceState(graphics, m_normalView->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
		commandList->SetAllResourcesStates(graphics, m_depthView->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

		Draw(graphics, commandList, *m_job, 0, 0, {});
		Draw(graphics, commandList, *m_blurJob, 1, m_targetViews[0]->GetOffsetInDescriptor(graphics), { 1.0f, 0.0f });
		Draw(graphics, commandList, *m_blurJob, 0, m_targetViews[1]->GetOffsetInDescriptor(graphics), { 0.0f, 1.0f });
	}

	// LightningPass has it bound, also while it isn't read
	commandList->SetResourceState(graphics, m_targets.front()->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void AmbientOcclusionPass::AddCommonBindables(Graphics& graphics, RenderGraphicsFullscreenStep& step)
{
	// input layout and constants
	for (const auto& bind : m_bindables)
		step.AddBindable(bind);

	step.SetAttributeBufferEntry(m_vertexBufferEntry);
	step.SetIndexBufferEntry(m_indexBufferEntry);
	step.AddBindable(BlendState::GetResource(graphics, {}));
	step.AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	step.AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void AmbientOcclusionPass::UpdateViews(Graphics& graphics)
{
	const DirectX::XMUINT2 size = m_targets.front()->GetSize();

	m_halfViewPort->SetRequestedDimensions({ static_cast<float>(size.x), static_cast<float>(size.y) });

	// writes into the slots they already have
	for (const auto& targetView : m_targetViews)
		targetView->Initialize(graphics);
}

void AmbientOcclusionPass::Draw(Graphics& graphics, CommandList* commandList, const RenderGraphicsFullscreenJob& job, unsigned int target, unsigned int sourceIndex, DirectX::XMFLOAT2 direction)
{
	// the blur reads the other target
	if (&job == m_blurJob.get())
		commandList->SetResourceState(graphics, m_targets[1 - target]->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

	commandList->SetResourceState(graphics, m_targets[target]->GetTexture(), D3D12_RESOURCE_STATE_RENDER_TARGET);
	commandList->SetRenderTarget(graphics, m_targets[target].get());
	m_halfViewPort->BindToCommandList(graphics, commandList);

	DynamicConstantBuffer::Data& data = m_pConstants->GetData();
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("sourceIndex") = sourceIndex;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("padding") = 0;
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("direction") = direction;
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("inverseProjectionScale") = { 1.0f / m_projection._11, 1.0f / m_projection._22 };
	*data.Get<DynamicConstantBuffer::ElementType::Float2>("depthValues") = { m_projection._33, m_projection._43 };
	*data.Get<DynamicConstantBuffer::ElementType::Float>("radius") = m_settings.radius;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("intensity") = m_settings.intensity;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("power") = m_settings.power;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("fadeDistance") = m_settings.fadeDistance;
	m_pConstants->SetUpdated(true);

	job.Execute(graphics, commandList);
}
