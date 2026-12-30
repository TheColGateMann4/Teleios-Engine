#include "ShadowPass.h"
#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"

#include "Scene/Scene.h"

#include "Graphics/Core/Pix.h"

#include <cstring>

ShadowPass::ShadowPass(Graphics& graphics, std::shared_ptr<DepthStencilViewArray> pointShadows, std::shared_ptr<DepthStencilViewArray> cascadeShadows, std::shared_ptr<DepthStencilViewArray> spotShadows)
{
	const auto addTarget = [&](ShadowMapType type, std::shared_ptr<DepthStencilViewArray> depthStencil, unsigned int size, unsigned int slices)
		{
			const float dimension = static_cast<float>(size);

			m_targets[static_cast<size_t>(type)] = { std::move(depthStencil), ViewPort::GetResource(graphics, DirectX::XMFLOAT2(dimension, dimension)), slices };
		};

	addTarget(ShadowMapType::pointCube, std::move(pointShadows), SceneLimits::pointShadowResolution, 6 * SceneLimits::maxPointShadows);
	addTarget(ShadowMapType::cascade, std::move(cascadeShadows), SceneLimits::cascadeResolution, SceneLimits::cascadeCount);
	addTarget(ShadowMapType::spot, std::move(spotShadows), SceneLimits::spotShadowResolution, SceneLimits::maxSpotShadows);

	// jobs take the depth format from here, all targets share it
	SetDepthStencilView(m_targets.front().depthStencil, ResourceDataOperation::clear);

	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
	m_rasterizerOptions.SetIsShadowRasterizer(true);
}

void ShadowPass::Initialize(Graphics& graphics, Scene& scene)
{
	GeometryPass::Initialize(graphics, scene);
}

void ShadowPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{

}

void ShadowPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{

}

RenderJob::JobType ShadowPass::GetWantedJob() const
{
	return RenderJob::JobType::Depth;
}

size_t ShadowPass::GetMaxInstanceCount(const Scene& scene) const
{
	return scene.GetShadowViews().size() * GeometryPass::GetMaxInstanceCount(scene);
}

void ShadowPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_redrawnViews.clear();

	// also of views which are not used now, they may come back
	if (scene.HaveShadowCastersChanged())
		m_drawnViews.fill(std::nullopt);

	const std::vector<ShadowView>& views = scene.GetShadowViews();

	for (size_t i = 0; i < views.size(); i++)
	{
		DirectX::XMFLOAT4X4 viewProjection;
		DirectX::XMStoreFloat4x4(&viewProjection, views[i].view * views[i].projection);

		std::optional<DirectX::XMFLOAT4X4>& drawn = m_drawnViews.at(views[i].cameraIndex - SceneLimits::maxCameras);

		if (drawn && std::memcmp(&*drawn, &viewProjection, sizeof(viewProjection)) == 0)
			continue;

		drawn = viewProjection;

		if (m_viewDraws.size() <= m_redrawnViews.size())
			m_viewDraws.emplace_back();

		AddDraws(instanceBuffer, scene, views[i].cameraIndex, m_viewDraws[m_redrawnViews.size()]);
		m_redrawnViews.push_back(i);
	}
}

void ShadowPass::AddStatistics(DrawStatistics& statistics) const
{
	statistics.jobs += m_jobs.size();

	// the lists past the redrawn views are old ones
	for (size_t i = 0; i < m_redrawnViews.size(); i++)
		AddDrawStatistics(statistics, m_viewDraws[i]);
}

void ShadowPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (!m_isCleared)
	{
		for (size_t type = 0; type < m_targets.size(); type++)
			for (unsigned int slice = 0; slice < m_targets[type].slices; slice++)
			{
				SetTarget(graphics, commandList, static_cast<ShadowMapType>(type), slice);
				ExecuteDraws(graphics, commandList, {});
			}

		m_isCleared = true;
	}

	const std::vector<ShadowView>& views = scene.GetShadowViews();

	for (size_t i = 0; i < m_redrawnViews.size(); i++)
	{
		const ShadowView& view = views.at(m_redrawnViews[i]);
		const unsigned int stage = view.cameraIndex - SceneLimits::maxCameras;

		BEGIN_COMMAND_LIST_EVENT(commandList, std::to_string(stage));
		START_CPU_EVENT(PIX_COLOR(255, 0, 0), std::to_string(stage).c_str());

		SetTarget(graphics, commandList, view.type, view.slice);
		SetCameraTransformIndex(view.cameraIndex);
		m_targets[static_cast<size_t>(view.type)].viewPort->BindToCommandList(graphics, commandList);
		ExecuteDraws(graphics, commandList, m_viewDraws[i]);

		END_CPU_EVENT();
		END_COMMAND_LIST_EVENT(commandList);
	}
}

void ShadowPass::SetTarget(Graphics& graphics, CommandList* commandList, ShadowMapType type, unsigned int slice)
{
	const std::shared_ptr<DepthStencilViewArray>& depthStencil = m_targets[static_cast<size_t>(type)].depthStencil;

	depthStencil->SetCurrentSlice(slice);
	SetDepthStencilView(depthStencil, ResourceDataOperation::clear);

	commandList->SetAllResourcesStates(graphics, depthStencil->GetResource(graphics), D3D12_RESOURCE_STATE_DEPTH_WRITE);
}
