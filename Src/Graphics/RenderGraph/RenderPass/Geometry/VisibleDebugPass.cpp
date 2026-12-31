#include "VisibleDebugPass.h"
#include "Graphics/Bindables/DepthStencilState.h"
#include "Graphics/Bindables/ViewPort.h"
#include "Graphics/Core/Graphics.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"

VisibleDebugPass::VisibleDebugPass(Graphics& graphics)
{
	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
	AddBindable(ViewPort::GetResource(graphics, {}, TargetSize::Output));
	m_rasterizerOptions.SetAliasedLine(true);
}

void VisibleDebugPass::SetView(const CameraComponent& camera)
{
	// drawn after upscaling, so without its jitter. Visibility is that of the camera itself
	SetCameraTransformIndex(SceneLimits::unjitteredCameraSlot);
	m_visibilityIndex = camera.cameraIndex;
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