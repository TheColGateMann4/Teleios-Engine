#pragma once
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Imgui/ImguiLayer.h"
#include "Graphics/RenderGraph/RenderGraph.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"
#include <unordered_set>

class Graphics;
class Scene;
class RenderStep;

class Renderer
{
public:
	void Initialize(Graphics& graphics);
	void GatherJobBindables();
	void InitializeJobs(Graphics& graphics);
	void InitializePasses(Graphics& graphics, Scene& scene);
	void UpdatePasses(Graphics& graphics, Scene& scene);
	void FinishInitialization(Graphics& graphics);
	void SubmitPassesJobs();
	void AssignNewJobsToPasses();
	void RemoveRenderData(const std::unordered_set<const RenderStep*>& steps);

	void Draw(Graphics& graphics, Scene& scene, float deltaTime);

	void DrawImguiWindow(Graphics& graphics);

	void SubmitRenderData(GraphicsRenderData renderData);

public:
	Pipeline& GetPipeline();
	ImguiLayer& GetImguiLayer();

private:
	Pipeline m_pipeline;
	ImguiLayer m_imguiLayer;
	RenderGraph m_renderGraph;
};