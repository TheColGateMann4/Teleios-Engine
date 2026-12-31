#include "ParticlePass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/RenderGraph/ParticleRenderData.h"

ParticlePass::ParticlePass(Graphics& graphics, std::shared_ptr<ParticleRenderData> renderData, std::shared_ptr<ShaderResourceViewMultiResource> depth)
	:
	ParticleDrawPass(std::move(renderData)),
	m_depth(std::move(depth))
{
	AddBindable(m_renderData->GetInstanceBuffer());
	AddBindable(m_renderData->GetEmitterBuffer());
	AddBindable(m_renderData->GetFrameBuffer());
	AddBindable(m_renderData->GetOrderBuffer());
	AddBindable(m_renderData->GetTrailBuffer());
	AddBindable(m_depth);
	AddBindable(DescriptorHeapBindable::GetResource({ {ShaderVisibilityGraphic::PixelShader, 0, 3} }));

	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, {{ ShaderVisibilityGraphic::PixelShader, 0 }}));
	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::AllShaders, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));

	AddBindable(Shader::GetResource(graphics, L"VS_Particle", ShaderType::VertexShader));
	AddBindable(Shader::GetResource(graphics, L"PS_Particle", ShaderType::PixelShader));
	AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	AddBindable(ViewPort::GetResource(graphics));

	// premultiplied alpha, additive particles write an alpha of 0
	{
		BlendRenderTargetOptions renderTargetOptions = {};
		renderTargetOptions.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
		renderTargetOptions.SetDestAlphaBlend(BlendOperationValue::InvertedSrcAlpha);

		BlendStateOptions blendStateOptions = {};
		blendStateOptions.SetRenderTargetOptions(renderTargetOptions);

		AddBindable(BlendState::GetResource(graphics, blendStateOptions));
	}

	{
		DepthStencilStateOptions depthStencilStateOptions = {};
		depthStencilStateOptions.SetDepthEnable(false);
		depthStencilStateOptions.SetDepthWriteMask(DepthWriteMask::Zero);

		AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
	}

	{
		ObjectRasterizerStateOptions rasterizerOptions = {};
		rasterizerOptions.SetCulling(CullingMode::cull_none);

		AddBindable(RasterizerState::GetResource(graphics, {}, rasterizerOptions));
	}
}

void ParticlePass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{
	RenderPass::SetCorrectStates(graphics, commandList);

	if (m_renderData->GetQuadCount() > 0)
		commandList->SetAllResourcesStates(graphics, m_depth->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

void ParticlePass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	const unsigned int quadCount = m_renderData->GetQuadCount();

	if (quadCount == 0)
		return;

	commandList->BeginRenderPass(graphics, this);

	Bind(graphics, commandList);
	commandList->Draw(graphics, 6 * quadCount);

	commandList->EndRenderPass(graphics);
}
