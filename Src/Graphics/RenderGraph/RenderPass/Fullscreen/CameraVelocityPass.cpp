#include "CameraVelocityPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"

CameraVelocityPass::CameraVelocityPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depthView)
	:
	FullscreenPass(graphics),
	m_depthView(std::move(depthView))
{

}

void CameraVelocityPass::Initialize(Graphics& graphics, Scene& scene)
{
	for (const auto& bind : m_bindables)
		m_step->AddBindable(bind);

	m_step->SetAttributeBufferEntry(m_vertexBufferEntry);
	m_step->SetIndexBufferEntry(m_indexBufferEntry);
	m_step->AddStaticBindable("velocityBuffer");
	m_step->AddBindable(m_depthView); // t0
	m_step->AddBindable(BlendState::GetResource(graphics, {}));
	m_step->AddBindable(Shader::GetResource(graphics, L"PS_CameraVelocity", ShaderType::PixelShader)); // ps
	m_step->AddBindable(Shader::GetResource(graphics, L"VS_Fullscreen", ShaderType::VertexShader)); // vs
	m_step->AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)); // topology
	m_step->AddBindable(GetViewPort(graphics)); // vp
	m_step->AddBindable(RasterizerState::GetResource(graphics, {}, {}));

	DepthStencilStateOptions depthStencilStateOptions = {};
	depthStencilStateOptions.SetDepthEnable(false);
	m_step->AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
}

bool CameraVelocityPass::IsActive(const Graphics& graphics) const
{
	return graphics.IsUpscaled();
}

void CameraVelocityPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{
	commandList->SetAllResourcesStates(graphics, m_depthView->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	RenderPass::SetCorrectStates(graphics, commandList);
}
