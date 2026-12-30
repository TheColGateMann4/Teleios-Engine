#include "ShadowPass.h"
#include "Scene/Components/PointLightComponent.h"
#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"

#include "Scene/Scene.h"

#include "Graphics/Core/Pix.h"

ShadowPass::ShadowPass(Graphics& graphics)
	:
	m_bufferCount(graphics.GetBufferCount())
{
	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
	AddBindable(ViewPort::GetResource(graphics, DirectX::XMFLOAT2(DepthStencilViewCubeMultiResource::faceSize, DepthStencilViewCubeMultiResource::faceSize)));
	m_rasterizerOptions.SetIsShadowRasterizer(true);
}

void ShadowPass::Initialize(Graphics& graphics, Scene& scene)
{
	GeometryPass::Initialize(graphics, scene);

	auto depthStencil = GetDepthStencilView();

	THROW_INTERNAL_ERROR_IF("Passed depth stencil to ShadowPass was of invalid type", depthStencil.resource == nullptr || depthStencil.resource->GetDepthStencilType() != DepthStencilType::cubeMultiResource);

	m_depthStencilViewCube = static_cast<DepthStencilViewCubeMultiResource*>(depthStencil.resource.get());
}

void ShadowPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{

}

void ShadowPass::OnResize(Graphics& graphics)
{
	// the order of the frame indices starts again, so the shadow maps of all frames are drawn again
	m_lastShadowLight = {};
}

RenderJob::JobType ShadowPass::GetWantedJob() const
{
	return RenderJob::JobType::Depth;
}

size_t ShadowPass::GetMaxInstanceCount() const
{
	return faceCount * GeometryPass::GetMaxInstanceCount();
}

void ShadowPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_redraw = false;

	const Entity lightEntity = scene.GetShadowLightEntity();
	const PointLightComponent* light = scene.GetRegistry().TryGet<PointLightComponent>(lightEntity);

	if (light == nullptr)
	{
		m_lastShadowLight = {};
		return;
	}

	const bool needsUpdating = lightEntity != m_lastShadowLight || light->shadowChanged || scene.HaveShadowCastersChanged();
	m_lastShadowLight = lightEntity;

	if (needsUpdating)
		m_framesLeftToUpdate = m_bufferCount;

	if (m_framesLeftToUpdate == 0)
		return;

	m_framesLeftToUpdate--;
	m_redraw = true;

	for (unsigned int i = 0; i < faceCount; i++)
		AddDraws(instanceBuffer, scene, light->shadowCameraIndex + i, m_faceDraws[i]);
}

void ShadowPass::AddStatistics(DrawStatistics& statistics) const
{
	statistics.jobs += m_jobs.size();

	// the lists keep the last redraw
	if (m_redraw)
		for (const std::vector<Draw>& draws : m_faceDraws)
			AddDrawStatistics(statistics, draws);
}

void ShadowPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (!m_redraw)
		return;

	const PointLightComponent* light = scene.GetShadowLight();

	for (unsigned int i = 0; i < faceCount; i++)
	{
		BEGIN_COMMAND_LIST_EVENT(commandList, std::to_string(i));
		START_CPU_EVENT(PIX_COLOR(255, 0, 0), std::to_string(i).c_str());

		SetActiveShadowCamera(*light, i);
		ExecuteDraws(graphics, commandList, m_faceDraws[i]);

		END_CPU_EVENT();
		END_COMMAND_LIST_EVENT(commandList);
	}
}

void ShadowPass::SetActiveShadowCamera(const PointLightComponent& light, unsigned int stage)
{
	SetCameraTransformIndex(light.shadowCameraIndex + stage);

	m_depthStencilViewCube->SetCurrentDepthBuffer(stage);
}
