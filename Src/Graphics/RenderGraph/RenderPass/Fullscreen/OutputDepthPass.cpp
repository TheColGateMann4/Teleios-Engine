#include "OutputDepthPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/RenderGraph/RenderPass/Geometry/GeometryPass.h"
#include "Scene/Scene.h"

#include <algorithm>

OutputDepthPass::OutputDepthPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depthView, std::vector<const GeometryPass*> depthUsers)
	:
	FullscreenPass(graphics),
	m_depthView(std::move(depthView)),
	m_depthUsers(std::move(depthUsers))
{
	// every pixel is written, so nothing has to be loaded
	SetDepthStencilView(graphics.GetOutputDepthStencil(), ResourceDataOperation::discard);
}

void OutputDepthPass::Initialize(Graphics& graphics, Scene& scene)
{
	for (const auto& bind : m_bindables)
		m_step->AddBindable(bind);

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);
	m_step->AddBindable(m_depthView); // t3
	m_step->AddBindable(BlendState::GetResource(graphics, {}));
	m_step->AddBindable(Shader::GetResource(graphics, L"PS_OutputDepth", ShaderType::PixelShader)); // ps
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	m_step->AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output)); // vp
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));

	DepthStencilStateOptions depthStencilStateOptions = {};
	depthStencilStateOptions.SetDepthComparisonFunction(ComparisonFunction::Always);
	m_step->AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
}

void OutputDepthPass::OnResize(Graphics& graphics)
{
	SetDepthStencilView(graphics.GetOutputDepthStencil(), ResourceDataOperation::discard);
}

void OutputDepthPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

void OutputDepthPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	// without upscaling the debug passes test against the depth of the scene itself
	if (!graphics.IsUpscaled()
		|| (!std::ranges::any_of(m_depthUsers, &GeometryPass::HasDraws) && scene.GetDebugDraw().GetVertices(DebugDepth::Tested).empty()))
		return;

	commandList->SetAllResourcesStates(graphics, m_depthView->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	RenderPass::SetCorrectStates(graphics, commandList);

	FullscreenPass::ExecutePass(graphics, commandList, scene);
}
