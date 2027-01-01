#include "RenderStages.h"

#include "RenderPass/RenderPass.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Resources/GraphicsTexture.h"

namespace
{
	// states of everything which RenderPassResources hands out. The passes of the engine after a stage
	// expect them as they were before it
	class ResourceStates
	{
	public:
		ResourceStates(Graphics& graphics, const RenderPassResources::Shared& shared)
			:
			m_targets{ shared.gBuffer[0], shared.gBuffer[1], shared.gBuffer[2], graphics.GetBackBuffer(), graphics.GetOutputBuffer(), graphics.GetSwapChainBuffer() },
			m_pDepth(graphics.GetDepthStencil()->GetResource(graphics))
		{
			for (size_t i = 0; i < m_targets.size(); i++)
				m_states[i] = m_targets[i]->GetResourceState(graphics);

			m_depthState = m_pDepth->GetResourceState(0);
		}

		void Restore(Graphics& graphics, CommandList* commandList) const
		{
			for (size_t i = 0; i < m_targets.size(); i++)
				commandList->SetResourceState(graphics, m_targets[i].get(), m_states[i]);

			commandList->SetAllResourcesStates(graphics, m_pDepth, m_depthState);
		}

	private:
		std::array<std::shared_ptr<RenderTarget>, 6> m_targets;
		std::array<D3D12_RESOURCE_STATES, 6> m_states = {};
		GraphicsTexture* m_pDepth;
		D3D12_RESOURCE_STATES m_depthState = {};
	};
}

void RenderStages::Initialize(Graphics& graphics, std::array<std::shared_ptr<BackBufferRenderTarget>, 3> gBuffer, std::vector<std::shared_ptr<ShaderResourceViewMultiResource>>& resourceViews)
{
	m_shared.graphics = &graphics;
	m_shared.gBuffer = std::move(gBuffer);
	m_shared.resourceViews = &resourceViews;

	for (size_t i = 0; i < stageCount; i++)
		m_resources[i] = std::make_unique<RenderPassResources>(m_shared, static_cast<RenderStage>(i));

	m_outputTarget = graphics.GetOutputBuffer();
}

void RenderStages::SetPosition(RenderStage stage, size_t passCount)
{
	m_positions.at(static_cast<size_t>(stage)) = passCount;
}

void RenderStages::Add(RenderStage stage, std::shared_ptr<RenderPass> pass)
{
	const size_t index = static_cast<size_t>(stage);

	m_passes.Add(stage, std::move(pass), index < stageCount ? m_resources[index].get() : nullptr);
}

void RenderStages::Remove(const RenderPass& pass)
{
	m_passes.Remove(pass);
}

ApplicationPasses::Lock RenderStages::Lock()
{
	return ApplicationPasses::Lock(m_passes);
}

void RenderStages::InitializePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	m_isReady = true;

	InitializeNew(graphics, pipeline, scene);
}

void RenderStages::InitializeNew(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	const ApplicationPasses::Lock lock(m_passes);

	for (size_t i = 0; i < stageCount; i++)
		for (ApplicationPasses::Entry& entry : m_passes.GetPasses(static_cast<RenderStage>(i)))
		{
			if (entry.isInitialized)
				continue;

			entry.pass->Initialize(graphics, scene);
			entry.pass->InitializePassResources(graphics, pipeline, scene);

			m_passes.SetInitialized(entry);
		}
}

void RenderStages::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// frames in flight may still draw with them
	for (std::shared_ptr<RenderPass>& pass : m_passes.TakeRemoved())
		graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(pass));

	InitializeNew(graphics, pipeline, scene);

	const ApplicationPasses::Lock lock(m_passes);

	for (size_t i = 0; i < stageCount; i++)
		for (ApplicationPasses::Entry& entry : m_passes.GetPasses(static_cast<RenderStage>(i)))
			entry.pass->Update(graphics, pipeline, scene);
}

void RenderStages::OnResize(Graphics& graphics)
{
	const ApplicationPasses::Lock lock(m_passes);

	const std::shared_ptr<RenderTarget> outputTarget = graphics.GetOutputBuffer();

	for (size_t i = 0; i < stageCount; i++)
		for (ApplicationPasses::Entry& entry : m_passes.GetPasses(static_cast<RenderStage>(i)))
		{
			if (!entry.isInitialized)
				continue;

			// upscaling switches the output between the scene and a target of its own
			if (static_cast<RenderStage>(i) == RenderStage::AfterUpscaling)
				for (size_t target = 0; target < entry.pass->GetRenderTargets().size(); target++)
					if (entry.pass->GetRenderTargets()[target].resource == m_outputTarget)
						entry.pass->ReplaceRenderTarget(target, outputTarget);

			entry.pass->OnResize(graphics);
		}

	m_outputTarget = outputTarget;
}

void RenderStages::Execute(Graphics& graphics, CommandList* commandList, Scene& scene, size_t passCount)
{
	for (size_t i = 0; i < stageCount; i++)
		if (m_positions[i] == passCount)
			ExecuteStage(graphics, commandList, scene, static_cast<RenderStage>(i));
}

void RenderStages::ExecuteStage(Graphics& graphics, CommandList* commandList, Scene& scene, RenderStage stage)
{
	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();
	GPUProfiler& gpuProfiler = graphics.GetProfiler().GetGPUProfiler();

	for (ApplicationPasses::Entry& entry : m_passes.GetPasses(stage))
	{
		RenderPass& pass = *entry.pass;

		// one which was added after the update of this frame is initialized in the next
		if (!m_isReady || !entry.isInitialized || !pass.IsActive(graphics))
			continue;

		CPUProfilerScope profilerScope(cpuProfiler, entry.name);
		gpuProfiler.BeginStep(graphics, commandList, entry.name);

		const ResourceStates states(graphics, m_shared);

		pass.SetCorrectStates(graphics, commandList);
		pass.Execute(graphics, commandList, scene);

		states.Restore(graphics, commandList);

		gpuProfiler.EndStep(graphics, commandList);
	}
}
