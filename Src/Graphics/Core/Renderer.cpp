#include "Renderer.h"

#include "Graphics/Core/Graphics.h"
#include "Scene/Scene.h"

#include "Graphics/Core/Pix.h"

void Renderer::RemoveRenderData(const std::vector<std::uint8_t>& removedIndices)
{
	m_renderGraph.RemoveRenderData(removedIndices);
}

void Renderer::AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture)
{
	m_renderGraph.AddRenderTexture(std::move(renderTexture));
}

void Renderer::AddPass(RenderStage stage, std::shared_ptr<RenderPass> renderPass)
{
	m_renderGraph.AddPass(stage, std::move(renderPass));
}

void Renderer::RemovePass(const RenderPass& renderPass)
{
	m_renderGraph.RemovePass(renderPass);
}

void Renderer::Initialize(Graphics& graphics)
{
	m_pipeline.Initialize(graphics);
	m_imguiLayer.Initialize(graphics);
	m_renderGraph.Initialize(graphics);
}

void Renderer::InitializeJobs(Graphics& graphics)
{
	m_renderGraph.InitializeJobs(graphics, m_pipeline);
}

void Renderer::InitializePasses(Graphics& graphics, Scene& scene)
{
	m_renderGraph.InitializePasses(graphics, m_pipeline, scene);
}

void Renderer::UpdatePasses(Graphics& graphics, Scene& scene)
{
	m_renderGraph.UpdatePasses(graphics, m_pipeline, scene);
}

void Renderer::PrepareParticles(Graphics& graphics, Scene& scene)
{
	m_renderGraph.PrepareParticles(graphics, m_pipeline, scene);
}

void Renderer::OnResize(Graphics& graphics)
{
	m_renderGraph.OnResize(graphics);
}

void Renderer::FinishInitialization(Graphics& graphics)
{
	m_pipeline.FinishInitialization(graphics);
}

void Renderer::SubmitPassesJobs()
{
	m_renderGraph.SubmitPassesJobs();
}

void Renderer::AssignNewJobsToPasses()
{
	m_renderGraph.AssignNewJobsToPasses();
}

void Renderer::Draw(Graphics& graphics, Scene& scene)
{
	START_CPU_EVENT(PIX_COLOR(255, 0, 255), "Rendering");

	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();
	GPUProfiler& gpuProfiler = graphics.GetProfiler().GetGPUProfiler();

	{
		// moved to graphics::BeginFrame(), 
		// we need to push copy events during runtime, we need to have command list open then
		// in future we will set up system that will synchronise command lists to support more dynamic and clean workflow
		//m_pipeline.BeginRender(graphics);

		//scene.InitializeGraphicResources(graphics);

		{
			CPUProfilerScope profilerScope(cpuProfiler, "Copies");

			m_pipeline.ExecuteCopyCalls(graphics);
		}

		auto* graphicsCommandList = m_pipeline.GetGraphicCommandList();

		// copies aren't allowed inside render passes, so this happens before all of them
		{
			CPUProfilerScope profilerScope(cpuProfiler, "Build instances");

			m_renderGraph.PrepareDraws(graphics, graphicsCommandList, scene);
		}

		gpuProfiler.EndStep(graphics, graphicsCommandList);

		graphicsCommandList->SetDescriptorHeap(graphics, &graphics.GetDescriptorHeap());

		m_renderGraph.Execute(graphics, graphicsCommandList, scene);

		gpuProfiler.EndFrame(graphics, graphicsCommandList);
	}

	{
		CPUProfilerScope profilerScope(cpuProfiler, "Close and execute");

		m_pipeline.FinishRender(graphics);

		// executing command lists
		m_pipeline.Execute(graphics);
	}

	END_CPU_EVENT();
}

void Renderer::DrawImguiWindow(Graphics& graphics)
{
	//m_renderGraph.Update(graphics, m_pipeline);
}

void Renderer::SubmitRenderData(GraphicsRenderData renderData)
{
	m_renderGraph.GetRenderManager().AddRenderData(renderData);
}

Pipeline& Renderer::GetPipeline()
{
	return m_pipeline;
}

ImguiLayer& Renderer::GetImguiLayer()
{
	return m_imguiLayer;
}

const TerrainStatistics& Renderer::GetTerrainStatistics() const
{
	return m_renderGraph.GetTerrainStatistics();
}

DrawStatistics Renderer::GetDrawStatistics() const
{
	return m_renderGraph.GetDrawStatistics();
}
