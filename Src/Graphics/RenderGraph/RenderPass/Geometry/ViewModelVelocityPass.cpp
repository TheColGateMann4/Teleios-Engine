#include "ViewModelVelocityPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"

#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"

namespace
{
	// the range of the depth buffer for view models, so that they are in front of the scene
	constexpr float maxViewModelDepth = 0.01f;
}

ViewModelVelocityPass::ViewModelVelocityPass(Graphics& graphics)
	:
	VelocityPass(graphics, SharedState{})
{
	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));

	// not shared through ResourceList, since its depth range differs
	std::shared_ptr<ViewPort> viewPort = std::make_shared<ViewPort>(graphics);
	viewPort->SetDepthRange(0.0f, maxViewModelDepth);

	AddBindable(std::move(viewPort));
}

void ViewModelVelocityPass::SetView(const CameraComponent& camera)
{
	SetCameraTransformIndex(SceneLimits::viewModelCameraSlot);
}

RenderJob::JobType ViewModelVelocityPass::GetWantedJob() const
{
	return RenderJob::JobType::ViewModelVelocity;
}

void ViewModelVelocityPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_draws.clear();

	if (!scene.HasMotionHistory())
		return;

	const std::uint8_t* levelBits = scene.GetLevelBits();

	AddFilteredDraws(instanceBuffer, scene.GetMirroredFlags(), m_draws, [&](const RenderGraphicsGeometryJob::Instance& instance)
		{
			return instance.IsOfLevel(levelBits);
		});
}
