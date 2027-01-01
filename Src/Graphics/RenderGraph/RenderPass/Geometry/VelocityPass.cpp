#include "VelocityPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"

#include "Scene/Scene.h"

VelocityPass::VelocityPass(Graphics& graphics)
	:
	VelocityPass(graphics, SharedState{})
{
	// against the depth of the scene itself, so exactly the visible pixels pass
	DepthStencilStateOptions depthStencilStateOptions = {};
	depthStencilStateOptions.SetDepthComparisonFunction(ComparisonFunction::Equal);
	depthStencilStateOptions.SetDepthWriteMask(DepthWriteMask::Zero);

	AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
	AddBindable(ViewPort::GetResource(graphics));
}

VelocityPass::VelocityPass(Graphics& graphics, SharedState)
{
	AddStaticBindable("previousTransformBuffer");
	AddStaticBindable("previousSkinMatrixBuffer"); // only read by the INPUT_SKINNING variant of VS
	AddStaticBindable("velocityBuffer");

	AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));
}

void VelocityPass::Initialize(Graphics& graphics, Scene& scene)
{
	GeometryPass::Initialize(graphics, scene);
}

RenderJob::JobType VelocityPass::GetWantedJob() const
{
	return RenderJob::JobType::Velocity;
}

size_t VelocityPass::GetMaxInstanceCount(const Scene& scene) const
{
	return scene.HasMotionHistory() ? GeometryPass::GetMaxInstanceCount(scene) : 0;
}

void VelocityPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_draws.clear();

	if (!scene.HasMotionHistory() || m_jobs.empty())
		return;

	const std::vector<std::uint8_t>& moved = scene.GetMovedIndices();
	const std::uint8_t* visibility = scene.GetVisibility(m_visibilityIndex).data();
	const std::uint8_t* levelBits = scene.GetLevelBits();

	AddFilteredDraws(instanceBuffer, scene.GetMirroredFlags(), m_draws, [&](const RenderGraphicsGeometryJob::Instance& instance)
		{
			return instance.sceneIndex < moved.size() && moved[instance.sceneIndex]
				&& visibility[instance.sceneIndex] && instance.IsOfLevel(levelBits);
		});
}

void VelocityPass::AddStatistics(DrawStatistics& statistics) const
{
	// the pass adds nothing to the picture of a scene which isn't upscaled
	if (!m_draws.empty())
		GeometryPass::AddStatistics(statistics);
}

bool VelocityPass::IsActive(const Graphics& graphics) const
{
	return graphics.IsUpscaled() && !m_draws.empty();
}
