#include "GeometryPass.h"

#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include "Graphics/Bindables/RootSignatureConstants.h"

#include "Graphics/RenderGraph/RenderJob/RenderGraphicsGeometryJob.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Graphics/Core/Graphics.h"

GeometryPass::GeometryPass()
{
	AddStaticBindable("cameraBuffer");
	AddStaticBindable("transformBuffer");
	
	DynamicConstantBuffer::Layout layout;
	layout.Add<DynamicConstantBuffer::ElementType::Int>("cameraTransformIndex");

	layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

	DynamicConstantBuffer::Data bufferData(layout);
	*bufferData.Get<DynamicConstantBuffer::ElementType::Int>("cameraTransformIndex") = 0;

	m_cameraRootConstant = std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 2}});

	AddBindable(m_cameraRootConstant);
}

void GeometryPass::Initialize(Graphics& graphics, Scene& scene)
{
	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	m_bindableContainer.Initialize(graphics, pipeline);
}

void GeometryPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	unsigned int currentCameraIndex = scene.GetActiveCameraComponent().cameraIndex;

	SetCameraTransformIndex(currentCameraIndex);

	m_bindableContainer.Update();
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

void GeometryPass::SortJobs()
{
	std::sort(
		m_jobs.begin(), m_jobs.end(),
		[](const std::unique_ptr<RenderGraphicsGeometryJob>& a, const std::unique_ptr<RenderGraphicsGeometryJob>& b)
		{
			// currently sorting by pointers, our only goal for now is just grouping the same-material render jobs together
			return a->GetStep()->GetMaterial() < b->GetStep()->GetMaterial();
		}
	);
}

RenderJob::JobType GeometryPass::GetWantedJob() const
{
	return RenderJob::JobType::None;
}

void GeometryPass::AssignRenderData(GraphicsRenderData renderData)
{
	THROW_INTERNAL_ERROR_IF("Tried to push non-geometry render job to GeometryPass", RenderJob::GetJobGroup(renderData.type) != RenderJob::JobGroup::Geometry);

	m_jobs.push_back(std::make_unique<RenderGraphicsGeometryJob>(renderData, this));
}

void GeometryPass::RemoveRenderData(const std::unordered_set<const RenderStep*>& steps)
{
	std::erase_if(m_jobs, [&](const std::unique_ptr<RenderGraphicsGeometryJob>& job)
		{
			return steps.contains(job->GetStep());
		});
}

void GeometryPass::GatherJobBindables()
{
	for (auto& job : m_jobs)
		job->GatherBindables();
}

void GeometryPass::InitializeJobs(Graphics& graphics, Pipeline& pipeline)
{
	for (auto& job : m_jobs)
		job->Initialize(graphics, pipeline);
}

RenderPassRasterizerStateOptions GeometryPass::GetRasterizerOptions() const
{
	return m_rasterizerOptions;
}

unsigned int GeometryPass::GetActiveCameraIndex() const
{
	return m_currentCameraIndex;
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
	commandList->BeginRenderPass(graphics, this);

	for (auto& job : m_jobs)
		if(job->IsValid(this, scene))
			job->Execute(graphics, commandList);

	commandList->EndRenderPass(graphics);
}