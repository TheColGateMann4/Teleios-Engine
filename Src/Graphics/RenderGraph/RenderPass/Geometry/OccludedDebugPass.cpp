#include "OccludedDebugPass.h"
#include "Graphics/Bindables/DepthStencilState.h"
#include "Graphics/Bindables/ViewPort.h"
#include "Graphics/Core/Graphics.h"

OccludedDebugPass::OccludedDebugPass(Graphics& graphics)
{
	DepthStencilStateOptions depthStencilStateOptions = {};
	depthStencilStateOptions.SetDepthComparisonFunction(ComparisonFunction::Greater);

	AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
	AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output));
	m_rasterizerOptions.SetAliasedLine(true);
}

void OccludedDebugPass::OnResize(Graphics& graphics)
{
	ReplaceRenderTarget(0, graphics.GetOutputBuffer());
	SetDepthStencilView(graphics.GetOutputDepthStencil());
}

RenderJob::JobType OccludedDebugPass::GetWantedJob() const
{
	return RenderJob::JobType::OccludedDebug;
}