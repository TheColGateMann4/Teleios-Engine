#include "FoliageVelocityPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"

FoliageVelocityPass::FoliageVelocityPass(Graphics& graphics, FoliagePass& foliage)
	:
	m_pFoliage(&foliage)
{
	foliage.AddSharedBindables(graphics, m_state.bindables);
	m_state.bindables.AddStaticBindable("velocityBuffer");

	DepthStencilStateOptions depthStencilOptions = {};
	depthStencilOptions.SetDepthComparisonFunction(ComparisonFunction::Equal);
	depthStencilOptions.SetDepthWriteMask(DepthWriteMask::Zero);

	const std::vector<ShaderMacro> vertexMacros = { { L"OUTPUT_VELOCITY" } };

	m_state.bindables.AddBindable(Shader::GetResource(graphics, L"VS_Foliage", ShaderType::VertexShader, vertexMacros));
	m_state.bindables.AddBindable(Shader::GetResource(graphics, L"PS_Velocity", ShaderType::PixelShader));
	m_state.bindables.AddBindable(DepthStencilState::GetResource(graphics, depthStencilOptions));
}

void FoliageVelocityPass::Initialize(Graphics& graphics, Scene& scene)
{
	FoliagePass::BuildState(graphics, *this, m_state);
}

bool FoliageVelocityPass::IsActive(const Graphics& graphics) const
{
	return graphics.IsUpscaled() && m_pFoliage->HasWindDraws();
}

void FoliageVelocityPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	m_pFoliage->DrawFields(graphics, commandList, *this, m_state, true);
}
