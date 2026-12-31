#include "PostProcessPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Scene/Scene.h"

#include <cstring>

PostProcessPass::PostProcessPass(Graphics& graphics, std::shared_ptr<ShaderResourceView> bloomView)
	:
	FullscreenPass(graphics),
	m_bloomView(std::move(bloomView))
{
	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Float3>("colorFilter");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("exposureScale");
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("toneMapping");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("contrast");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("saturation");
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("srgbOutput");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("vignetteStrength");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("vignetteRadius");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("vignetteSoftness");
	layout.Add<DynamicConstantBuffer::ElementType::Uint>("dither");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("bloomIntensity");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("bloomThreshold");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("bloomKnee");
	layout.Add<DynamicConstantBuffer::ElementType::Float>("padding");

	DynamicConstantBuffer::Data bufferData(layout);

	std::shared_ptr<CachedConstantBuffer> constantBuffer = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 0} }, true);

	m_pConstantBuffer = constantBuffer.get();
	m_bindables.push_back(std::move(constantBuffer));
}

void PostProcessPass::Initialize(Graphics& graphics, Scene& scene)
{
	m_sceneView = std::make_shared<ShaderResourceViewMultiResource>(graphics, graphics.GetOutputBuffer().get(), 0);

	for (const auto& bind : m_bindables)
		m_step->AddBindable(bind);

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);
	m_step->AddBindable(m_sceneView); // t0
	m_step->AddBindable(m_bloomView); // t1
	m_step->AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP));
	m_step->AddBindable(BlendState::GetResource(graphics, {}));
	m_step->AddBindable(Shader::GetResource(graphics, L"PS_PostProcess", ShaderType::PixelShader)); // ps
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	m_step->AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output)); // vp
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));
}

void PostProcessPass::InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	UpdateConstants(graphics, scene.GetPostProcess());
}

void PostProcessPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const PostProcessConstants constants = GetPostProcessConstants(scene.GetPostProcess());

	if (std::memcmp(&constants, &m_constants, sizeof(constants)) != 0)
		UpdateConstants(graphics, scene.GetPostProcess());
}

void PostProcessPass::OnResize(Graphics& graphics)
{
	// upscaling switches between the back buffer and a target of its own
	m_sceneView->SetTarget(graphics.GetOutputBuffer().get());
	m_sceneView->RewriteDescriptors(graphics);
}

void PostProcessPass::PreDraw(Graphics& graphics, CommandList* commandList)
{
	commandList->SetResourceState(graphics, graphics.GetOutputBuffer()->GetTexture(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void PostProcessPass::PostDraw(Graphics& graphics, CommandList* commandList)
{
	commandList->SetResourceState(graphics, graphics.GetOutputBuffer()->GetTexture(graphics), D3D12_RESOURCE_STATE_RENDER_TARGET);
}

void PostProcessPass::UpdateConstants(Graphics& graphics, const PostProcessSettings& settings)
{
	m_constants = GetPostProcessConstants(settings);

	DynamicConstantBuffer::Data& data = m_pConstantBuffer->GetData();
	*data.Get<DynamicConstantBuffer::ElementType::Float3>("colorFilter") = m_constants.colorFilter;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("exposureScale") = m_constants.exposureScale;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("toneMapping") = m_constants.toneMapping;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("contrast") = m_constants.contrast;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("saturation") = m_constants.saturation;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("srgbOutput") = m_constants.srgbOutput;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("vignetteStrength") = m_constants.vignetteStrength;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("vignetteRadius") = m_constants.vignetteRadius;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("vignetteSoftness") = m_constants.vignetteSoftness;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("dither") = m_constants.dither;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("bloomIntensity") = m_constants.bloomIntensity;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("bloomThreshold") = m_constants.bloomThreshold;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("bloomKnee") = m_constants.bloomKnee;

	m_pConstantBuffer->Update(graphics);
}
