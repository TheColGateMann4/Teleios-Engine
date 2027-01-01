#pragma once
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Imgui/ImguiLayer.h"
#include "Graphics/RenderGraph/RenderGraph.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"

class Graphics;
class Scene;
class RenderTexture;
struct TerrainStatistics;
class UiGraphicsBackend;

class Renderer
{
public:
	void Initialize(Graphics& graphics);
	void InitializeJobs(Graphics& graphics);
	void InitializePasses(Graphics& graphics, Scene& scene);
	void UpdatePasses(Graphics& graphics, Scene& scene);
	void PrepareParticles(Graphics& graphics, Scene& scene);
	void OnResize(Graphics& graphics);
	void FinishInitialization(Graphics& graphics);
	void SubmitPassesJobs();
	void AssignNewJobsToPasses();
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);
	void AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture);

	// a pass of the application, which runs at the place of 'stage' after those added to it before. It is
	// initialized before it draws for the first time. Both can be called at any time, except from inside of a pass.
	// A GeometryPass can't be added
	void AddPass(RenderStage stage, std::shared_ptr<RenderPass> renderPass);
	void RemovePass(const RenderPass& renderPass);

	void Draw(Graphics& graphics, Scene& scene);

	void DrawImguiWindow(Graphics& graphics);

	void SubmitRenderData(GraphicsRenderData renderData);

	// draws the interface of the game, nullptr if there is none. Set by the backend itself
	void SetUiBackend(UiGraphicsBackend* backend) { m_pUiBackend = backend; }
	UiGraphicsBackend* GetUiBackend() const { return m_pUiBackend; }

public:
	Pipeline& GetPipeline();
	ImguiLayer& GetImguiLayer();
	DrawStatistics GetDrawStatistics() const; // of the last drawn frame
	const TerrainStatistics& GetTerrainStatistics() const; // same

private:
	Pipeline m_pipeline;
	ImguiLayer m_imguiLayer;
	RenderGraph m_renderGraph;
	UiGraphicsBackend* m_pUiBackend = nullptr;
};