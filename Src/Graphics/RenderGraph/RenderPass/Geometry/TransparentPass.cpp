#include "TransparentPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/InstanceBuffer.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

TransparentPass::TransparentPass(Graphics& graphics, std::shared_ptr<ViewPort> viewPort)
{
	// the resources of Lighting.hlsli, shadow maps are added by the render graph
	AddStaticBindable("sceneLighting");
	AddStaticBindable("lightBuffer");
	AddStaticBindable("spotLightBuffer");
	AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER, {{ ShaderVisibilityGraphic::PixelShader, 1, 1 }}, D3D12_COMPARISON_FUNC_LESS_EQUAL));

	// premultiplied alpha, so specular light stays on clear surfaces
	{
		BlendRenderTargetOptions renderTargetOptions = {};
		renderTargetOptions.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
		renderTargetOptions.SetDestAlphaBlend(BlendOperationValue::InvertedSrcAlpha);

		BlendStateOptions blendStateOptions = {};
		blendStateOptions.SetRenderTargetOptions(renderTargetOptions);

		AddBindable(BlendState::GetResource(graphics, blendStateOptions));
	}

	DepthStencilStateOptions depthStencilStateOptions = {};
	depthStencilStateOptions.SetDepthWriteMask(DepthWriteMask::Zero);

	AddBindable(DepthStencilState::GetResource(graphics, depthStencilStateOptions));
	AddBindable(viewPort ? std::move(viewPort) : ViewPort::GetResource(graphics));
}

void TransparentPass::Initialize(Graphics& graphics, Scene& scene)
{
	GeometryPass::Initialize(graphics, scene);

	// jobs only create the descriptors of their steps
	for (DescriptorBindable* descriptorBindable : m_bindableContainer.GetDescriptorBindables())
		descriptorBindable->Initialize(graphics);
}

void TransparentPass::SetView(const CameraComponent& camera)
{
	GeometryPass::SetView(camera);

	DirectX::XMStoreFloat4x4(&m_view, camera.view);
}

RenderJob::JobType TransparentPass::GetWantedJob() const
{
	return RenderJob::JobType::Transparent;
}

void TransparentPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	m_draws.clear();
	m_sortedInstances.clear();

	if (m_jobs.empty())
		return;

	const std::uint8_t* visibility = scene.GetVisibility(m_currentCameraIndex).data();
	const std::uint8_t* levelBits = scene.GetLevelBits();
	const std::vector<BoundingBox>& bounds = scene.GetWorldBounds();
	const DirectX::XMMATRIX view = DirectX::XMLoadFloat4x4(&m_view);
	const std::uint8_t* mirrored = scene.GetMirroredFlags();

	for (unsigned int jobIndex = 0; jobIndex < m_jobs.size(); jobIndex++)
	{
		const RenderGraphicsGeometryJob& job = *m_jobs[jobIndex];

		if (!job.IsInstancingAllowed() && !job.GetStep()->IsEnabled())
			continue;

		for (const RenderGraphicsGeometryJob::Instance& instance : job.GetInstances())
		{
			if (!visibility[instance.sceneIndex] || !instance.IsOfLevel(levelBits))
				continue;

			const BoundingBox& box = bounds[instance.sceneIndex];

			const DirectX::XMVECTOR center = DirectX::XMVectorScale(DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&box.min), DirectX::XMLoadFloat3(&box.max)), 0.5f);

			// the camera is at the origin of view space
			const float distance = DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(DirectX::XMVector3Transform(center, view)));

			// both windings of a job are sorted as jobs of their own, since they can't share a draw
			const unsigned int windingIndex = mirrored && mirrored[instance.sceneIndex] ? 1 : 0;

			m_sortedInstances.push_back({ distance, instance.sceneIndex, jobIndex * 2 + windingIndex });
		}
	}

	TransparentSorting::Sort(m_sortedInstances, m_runs);

	instanceBuffer.EnsureSpaceFor(m_sortedInstances.size());

	const unsigned int firstInstance = instanceBuffer.GetWrittenCount();

	for (const TransparentSorting::Instance& instance : m_sortedInstances)
		instanceBuffer.Push(instance.sceneIndex);

	for (const TransparentSorting::Run& run : m_runs)
		m_draws.push_back({ m_jobs[run.jobIndex / 2].get(), firstInstance + run.first, run.count, run.jobIndex % 2 != 0 });
}
