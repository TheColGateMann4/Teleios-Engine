#pragma once
#include "Includes/CppIncludes.h"
#include "RenderPass/RenderPass.h"
#include "RenderManager.h"
#include "DrawStatistics.h"

class Graphics;
class Pipeline;
class Scene;
class CommandList;
class GeometryPass;
class InstanceBuffer;
class ParticleRenderData;
class BackBufferRenderTarget;
class ShaderResourceViewMultiResource;
class RenderTexture;
class RenderTextureViews;
class ShadowPass;
class FoliagePass;
class DecalPass;
class WaterPass;

class RenderGraph
{
public:
	RenderGraph();
	~RenderGraph();

	void Initialize(Graphics& graphics);

	void InitializeJobs(Graphics& graphics, Pipeline& pipeline);

	void InitializePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	void UpdatePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	// buffers of the visible particles. Records copies, so it has to be outside of render passes
	void PrepareParticles(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	// resizes the render targets of the graph and writes all views of window-sized textures again
	void OnResize(Graphics& graphics);

	// submits jobs that passes created
	void SubmitPassesJobs();

	void AssignNewJobsToPasses();

	// drops instances whose scene index is flagged
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);

	// builds the instance lists of the frame. Records copies, so it has to be outside of render passes
	void PrepareDraws(Graphics& graphics, CommandList* commandList, Scene& scene);

	// cameras can draw into it
	void AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture);

	void Execute(Graphics& graphics, CommandList* commandList, Scene& scene);

	RenderManager& GetRenderManager();

	// of the geometry passes, as of the last PrepareDraws
	DrawStatistics GetDrawStatistics() const;
	
private:
	void AddRenderPass(std::shared_ptr<RenderPass> renderPass);

private:
	std::vector<std::shared_ptr<RenderPass>> m_renderPasses;
	std::vector<GeometryPass*> m_geometryPasses;
	RenderManager m_renderManager;
	std::shared_ptr<InstanceBuffer> m_instanceBuffer;
	std::shared_ptr<ParticleRenderData> m_particleData;
	std::unique_ptr<RenderTextureViews> m_renderTextureViews;
	const RenderPass* m_pShadowPass = nullptr; // render textures are drawn after it
	FoliagePass* m_pFoliagePass = nullptr;
	DecalPass* m_pDecalPass = nullptr;
	WaterPass* m_pWaterPass = nullptr;

	// of the size of the window
	std::vector<std::shared_ptr<BackBufferRenderTarget>> m_renderTargets;
	std::vector<std::shared_ptr<ShaderResourceViewMultiResource>> m_resourceViews;
};