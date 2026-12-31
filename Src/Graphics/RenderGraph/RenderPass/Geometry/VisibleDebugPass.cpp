#include "VisibleDebugPass.h"
#include "Graphics/Bindables/DepthStencilState.h"
#include "Graphics/Bindables/ViewPort.h"
#include "Graphics/Core/Graphics.h"

VisibleDebugPass::VisibleDebugPass(Graphics& graphics)
{
	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
	AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output));
	m_rasterizerOptions.SetAliasedLine(true);
}

void VisibleDebugPass::OnResize(Graphics& graphics)
{
	ReplaceRenderTarget(0, graphics.GetOutputBuffer());
	SetDepthStencilView(graphics.GetOutputDepthStencil());
}

RenderJob::JobType VisibleDebugPass::GetWantedJob() const
{
	return RenderJob::JobType::VisibleDebug;
}