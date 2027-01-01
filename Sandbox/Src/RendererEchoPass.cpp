#include "RendererEchoPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/RenderGraph/RenderPassResources.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include <cstring>

RendererEchoPass::RendererEchoPass(Graphics& graphics)
	:
	FullscreenPass(graphics)
{
	// has to match the constants of PS_RendererEcho.hlsl
	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Float>("decay");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("threshold");

	DynamicConstantBuffer::Data data(layout);
	std::memset(data.GetPtr(), 0, data.GetLayout().GetSize());

	m_constants = std::make_shared<CachedConstantBuffer>(graphics, data, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 0} });
}

void RendererEchoPass::Initialize(Graphics& graphics, Scene& scene)
{
	const RenderPassResources& resources = GetStageResources();

	AddRenderTarget(resources.GetColorTarget());

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);

	for (const auto& bindable : m_bindables)
		m_step->AddBindable(bindable);

	CreatePicture(graphics, m_current, 0);
	CreatePicture(graphics, m_history, 1);

	m_step->AddBindable(m_constants);
	m_step->AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));

	// replaces the color, and keeps the alpha of the scene
	{
		BlendRenderTargetOptions target;
		target.SetSrcAlphaBlend(BlendOperationValue::Zero);
		target.SetDestAlphaBlend(BlendOperationValue::One);

		BlendStateOptions options;
		options.SetRenderTargetOptions(target);

		m_step->AddBindable(BlendState::GetResource(graphics, options));
	}

	m_step->AddBindable(Shader::GetResource(graphics, L"PS_RendererEcho", ShaderType::PixelShader));
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader));
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	m_step->AddBindable(ViewPort::GetResource(graphics, {}, resources.GetTargetSize()));
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void RendererEchoPass::CreatePicture(Graphics& graphics, Picture& picture, unsigned int slot)
{
	const DXGI_FORMAT format = GetRenderTargets().front().resource->GetFormat();

	picture.target = std::make_shared<ScaledRenderTarget>(graphics, format, 0, GetStageResources().GetTargetSize());
	picture.target->Allocate(graphics);
	picture.view = std::make_shared<ShaderResourceView>(graphics, picture.target->GetTexture(), 0, slot);
	m_step->AddBindable(picture.view);
}

void RendererEchoPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// the job gave the views their slots, which have to be freed with the pass
	for (Picture* picture : { &m_current, &m_history })
		picture->descriptor = graphics.GetDescriptorHeap().MakeOwner(picture->view->GetOffsetInDescriptor(graphics));
}

void RendererEchoPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	DynamicConstantBuffer::Data& data = m_constants->GetData();

	const float decay = m_hasHistory ? m_decay : 0.0f;

	*data.Get<DynamicConstantBuffer::ElementType::Float>("decay") = decay;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("threshold") = 0.8f;

	// here and not while drawing, see the recipe of passes of the application
	m_constants->Update(graphics);
}

void RendererEchoPass::OnResize(Graphics& graphics)
{
	for (Picture* picture : { &m_current, &m_history })
	{
		picture->target->Resize(graphics);
		picture->view->Initialize(graphics);
	}

	m_hasHistory = false;
}

void RendererEchoPass::Copy(Graphics& graphics, CommandList* commandList, Picture& destination)
{
	RenderTarget* source = GetRenderTargets().front().resource.get();

	commandList->SetResourceState(graphics, source, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commandList->SetResourceState(graphics, destination.target->GetTexture(), D3D12_RESOURCE_STATE_COPY_DEST);
	commandList->CopyResource(graphics, destination.target->GetResource(graphics), source->GetResource(graphics));

	commandList->SetResourceState(graphics, destination.target->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	commandList->SetResourceState(graphics, source, D3D12_RESOURCE_STATE_RENDER_TARGET);
}

void RendererEchoPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	// copies aren't allowed inside of render passes
	Copy(graphics, commandList, m_current);

	// without a history yet, the shader doesn't use what is in it, but its state has to fit
	commandList->SetResourceState(graphics, m_history.target->GetTexture(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

	FullscreenPass::ExecutePass(graphics, commandList, scene);

	Copy(graphics, commandList, m_history);
	m_hasHistory = true;
}

std::string RendererEchoPass::GetName() const
{
	return "Echo";
}

void RendererEchoPass::SetDecay(float decay)
{
	m_decay = decay;
}
