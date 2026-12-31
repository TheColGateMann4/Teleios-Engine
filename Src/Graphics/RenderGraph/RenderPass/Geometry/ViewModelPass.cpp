#include "ViewModelPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/InstanceBuffer.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"

ViewModelPass::ViewModelPass(Graphics& graphics)
{
	// the resources of Lighting.hlsli, shadow maps are added by the render graph
	AddStaticBindable("sceneLighting");
	AddStaticBindable("lightBuffer");
	AddStaticBindable("spotLightBuffer");
	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::PixelShader, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));

	AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));
	AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
	AddBindable(ViewPort::GetResource(graphics));
}

void ViewModelPass::Initialize(Graphics& graphics, Scene& scene)
{
	GeometryPass::Initialize(graphics, scene);

	// jobs only create the descriptors of their steps
	for (DescriptorBindable* descriptorBindable : m_bindableContainer.GetDescriptorBindables())
		descriptorBindable->Initialize(graphics);
}

void ViewModelPass::InitializeJobs(Graphics& graphics, Pipeline& pipeline)
{
	if (!m_depthStencil && !m_newRenderData.empty())
	{
		m_depthStencil = std::make_shared<DepthStencilViewMultiResource>(graphics);
		SetDepthStencilView(m_depthStencil, ResourceDataOperation::clear);
	}

	GeometryPass::InitializeJobs(graphics, pipeline);
}

void ViewModelPass::SetView(const CameraComponent& camera)
{
	SetCameraTransformIndex(SceneLimits::viewModelCameraSlot);
}

RenderJob::JobType ViewModelPass::GetWantedJob() const
{
	return RenderJob::JobType::ViewModel;
}

void ViewModelPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_draws.clear();

	const std::uint8_t* levelBits = scene.GetLevelBits();

	for (const auto& job : m_jobs)
	{
		if (!job->IsInstancingAllowed() && !job->GetStep()->IsEnabled())
			continue;

		const auto& instances = job->GetInstances();

		instanceBuffer.EnsureSpaceFor(instances.size());

		const unsigned int firstInstance = instanceBuffer.GetWrittenCount();

		for (const RenderGraphicsGeometryJob::Instance& instance : instances)
			if (instance.IsOfLevel(levelBits))
				instanceBuffer.Push(instance.sceneIndex);

		const unsigned int instanceCount = instanceBuffer.GetWrittenCount() - firstInstance;

		if (instanceCount > 0)
			m_draws.push_back({ job.get(), firstInstance, instanceCount });
	}
}

void ViewModelPass::OnResize(Graphics& graphics)
{
	if (m_depthStencil)
		m_depthStencil->Resize(graphics);
}

void ViewModelPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{
	if (!m_draws.empty())
		GeometryPass::SetCorrectStates(graphics, commandList);
}

void ViewModelPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	// without view models there is nothing to clear either
	if (!m_draws.empty())
		ExecuteDraws(graphics, commandList, m_draws);
}
