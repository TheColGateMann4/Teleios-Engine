#include "GeometryPass.h"

#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include "Graphics/Bindables/RootSignatureConstants.h"
#include "Graphics/Bindables/InstanceBuffer.h"

#include "Graphics/RenderGraph/RenderJob/RenderGraphicsGeometryJob.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Graphics/Core/Graphics.h"

GeometryPass::GeometryPass()
{
	AddStaticBindable("cameraBuffer");
	AddStaticBindable("transformBuffer");
	AddStaticBindable("instancePropertiesBuffer");
	AddStaticBindable("instanceBuffer");
	AddStaticBindable("skinMatrixBuffer"); // only read by the INPUT_SKINNING variant of VS
	AddStaticBindable("skinOffsetBuffer");
	
	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Int>("cameraTransformIndex");

	layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

	DynamicConstantBuffer::Data bufferData(layout);
	*bufferData.Get<DynamicConstantBuffer::ElementType::Int>("cameraTransformIndex") = 0;

	m_cameraRootConstant = std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 2}});

	AddBindable(m_cameraRootConstant);

	{
		DynamicConstantBuffer::Layout instanceLayout;
		instanceLayout.Add<DynamicConstantBuffer::ElementType::Uint>("firstInstance");

		instanceLayout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data instanceData(instanceLayout);
		*instanceData.Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = 0;

		m_instanceRootConstant = std::make_shared<RootSignatureConstants>(instanceData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 3}});

		AddBindable(m_instanceRootConstant);
	}

	{
		DynamicConstantBuffer::Layout mipLayout;
		mipLayout.Add<DynamicConstantBuffer::ElementType::Float>("mipBias");

		mipLayout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data mipData(mipLayout);
		*mipData.Get<DynamicConstantBuffer::ElementType::Float>("mipBias") = 0.0f;

		m_mipBiasRootConstant = std::make_shared<RootSignatureConstants>(mipData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 3}});

		AddBindable(m_mipBiasRootConstant);
	}
}

void GeometryPass::Initialize(Graphics& graphics, Scene& scene)
{
	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	m_bindableContainer.Initialize(graphics, pipeline);
}

void GeometryPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	SetView(scene.GetActiveCameraComponent());

	{
		const float mipBias = graphics.IsUpscaled() ? graphics.GetTemporalState().mipBias : 0.0f;
		float& current = *m_mipBiasRootConstant->GetData().Get<DynamicConstantBuffer::ElementType::Float>("mipBias");

		if (current != mipBias)
		{
			current = mipBias;
			m_mipBiasRootConstant->SetUpdated(true);
		}
	}

	m_bindableContainer.Update();
}

void GeometryPass::SetView(const CameraComponent& camera)
{
	SetCameraTransformIndex(camera.cameraIndex);
	m_visibilityIndex = camera.cameraIndex;
}

void GeometryPass::PrepareViewDraws(InstanceBuffer& instanceBuffer, const Scene& scene, size_t view)
{
	if (m_offscreenDraws.size() <= view)
		m_offscreenDraws.resize(view + 1);

	PrepareDraws(instanceBuffer, scene);

	m_draws.swap(m_offscreenDraws[view]);
}

void GeometryPass::UseViewDraws(size_t view)
{
	m_draws.swap(m_offscreenDraws.at(view));
}

void GeometryPass::AddBindable(std::shared_ptr<Bindable> bindable)
{
	m_bindableContainer.AddBindable(std::move(bindable));
}

void GeometryPass::AddStaticBindable(const char* staticBindableName)
{
	m_bindableContainer.AddStaticBindable(staticBindableName);
}

const BindableContainer& GeometryPass::GetBindableContainer() const
{
	return m_bindableContainer;
}

RenderJob::JobType GeometryPass::GetWantedJob() const
{
	return RenderJob::JobType::None;
}

void GeometryPass::AssignRenderData(GraphicsRenderData renderData)
{
	THROW_INTERNAL_ERROR_IF("Tried to push non-geometry render job to GeometryPass", RenderJob::GetJobGroup(renderData.type) != RenderJob::JobGroup::Geometry);

	m_newRenderData.push_back(renderData);
}

void GeometryPass::RemoveRenderData(const std::vector<std::uint8_t>& removedIndices)
{
	std::erase_if(m_newRenderData, [&](const GraphicsRenderData& renderData)
		{
			return removedIndices[static_cast<RenderGraphicsGeometryStep*>(renderData.step)->GetSceneIndex()] != 0;
		});

	std::erase_if(m_jobs, [&](const std::unique_ptr<RenderGraphicsGeometryJob>& job)
		{
			job->RemoveInstances(removedIndices);

			if (!job->GetInstances().empty())
				return false;

			m_jobsByKey.erase(job->GetGroupKey());

			return true;
		});
}

void GeometryPass::InitializeJobs(Graphics& graphics, Pipeline& pipeline)
{
	GeometryJobCache cache;

	for (const GraphicsRenderData& renderData : m_newRenderData)
	{
		RenderGraphicsGeometryStep* step = static_cast<RenderGraphicsGeometryStep*>(renderData.step);

		RenderGraphicsGeometryJob::BuildGroupKey(*step, m_scratchKey);

		const auto found = m_jobsByKey.find(m_scratchKey);

		if (found != m_jobsByKey.end())
		{
			found->second->AddInstance(step);
			continue;
		}

		// jobs are in the order of first appearance
		auto job = std::make_unique<RenderGraphicsGeometryJob>(renderData, this, m_scratchKey);
		job->Initialize(graphics, pipeline, cache);

		m_jobsByKey.emplace(m_scratchKey, job.get());
		m_jobs.push_back(std::move(job));
	}

	m_newRenderData.clear();
}

RenderPassRasterizerStateOptions GeometryPass::GetRasterizerOptions() const
{
	return m_rasterizerOptions;
}

bool GeometryPass::HasDraws() const
{
	return !m_draws.empty();
}

size_t GeometryPass::GetMaxInstanceCount(const Scene& scene) const
{
	size_t count = 0;

	for (const auto& job : m_jobs)
		count += job->GetInstances().size();

	return count;
}

void GeometryPass::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	AddDraws(instanceBuffer, scene, m_visibilityIndex, m_draws);
}

void GeometryPass::AddStatistics(DrawStatistics& statistics) const
{
	statistics.jobs += m_jobs.size();
	AddDrawStatistics(statistics, m_draws);
}

void GeometryPass::AddDrawStatistics(DrawStatistics& statistics, const std::vector<Draw>& draws)
{
	statistics.draws += draws.size();

	for (const Draw& draw : draws)
		statistics.instances += draw.instanceCount;
}

void GeometryPass::AddDraws(InstanceBuffer& instanceBuffer, const Scene& scene, unsigned int cameraIndex, std::vector<Draw>& draws) const
{
	draws.clear();

	if (m_jobs.empty())
		return;

	const std::uint8_t* visibility = scene.GetVisibility(cameraIndex).data();
	const std::uint8_t* levelBits = scene.GetLevelBits();

	AddFilteredDraws(instanceBuffer, scene.GetMirroredFlags(), draws, [&](const RenderGraphicsGeometryJob::Instance& instance)
		{
			return visibility[instance.sceneIndex] && instance.IsOfLevel(levelBits);
		});
}

void GeometryPass::SetCameraTransformIndex(unsigned int cameraIndex)
{
	if (m_currentCameraIndex == cameraIndex)
		return;

	*m_cameraRootConstant->GetData().Get<DynamicConstantBuffer::ElementType::Int>("cameraTransformIndex") = cameraIndex;
	m_cameraRootConstant->SetUpdated(true);

	m_currentCameraIndex = cameraIndex;
}

void GeometryPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	ExecuteDraws(graphics, commandList, m_draws);
}

void GeometryPass::ExecuteDraws(Graphics& graphics, CommandList* commandList, const std::vector<Draw>& draws)
{
	commandList->BeginRenderPass(graphics, this);

	for (const Draw& draw : draws)
	{
		*m_instanceRootConstant->GetData().Get<DynamicConstantBuffer::ElementType::Uint>("firstInstance") = draw.firstInstance;
		m_instanceRootConstant->SetUpdated(true);

		if (draw.isMirrored)
			draw.job->ExecuteMirrored(graphics, commandList, draw.instanceCount);
		else
			draw.job->Execute(graphics, commandList, draw.instanceCount);
	}

	commandList->EndRenderPass(graphics);
}
