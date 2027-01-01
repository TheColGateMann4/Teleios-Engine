#pragma once
#include "Includes/CppIncludes.h"
#include "RenderPass/RenderPass.h"
#include "RenderManager.h"
#include "DrawStatistics.h"
#include "RenderStage.h"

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
class TerrainPass;
struct TerrainStatistics;
class WaterPass;
class ScaledRenderTarget;
class ShaderResourceView;
class GraphicsTexture;
class RenderStages;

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

	// resizes the render targets of the graph and writes all views of resized textures again
	void OnResize(Graphics& graphics);

	// submits jobs that passes created
	void SubmitPassesJobs();

	void AssignNewJobsToPasses();

	// drops instances whose scene index is flagged
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);

	// builds the instance lists of the frame. Records copies, so it has to be outside of render passes
	void PrepareDraws(Graphics& graphics, CommandList* commandList, Scene& scene);

	// passes of the application, see Renderer::AddPass
	void AddPass(RenderStage stage, std::shared_ptr<RenderPass> renderPass);
	void RemovePass(const RenderPass& renderPass);

	// cameras can draw into it
	void AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture);

	void Execute(Graphics& graphics, CommandList* commandList, Scene& scene);

	RenderManager& GetRenderManager();

	// motion of every pixel of the scene while it is upscaled, 1x1 otherwise. UV of the last frame minus that of this one
	GraphicsTexture* GetVelocityTexture() const;

	// of the geometry passes, as of the last PrepareDraws
	DrawStatistics GetDrawStatistics() const;
	const TerrainStatistics& GetTerrainStatistics() const;
	
private:
	void AddRenderPass(std::shared_ptr<RenderPass> renderPass);

private:
	std::vector<std::shared_ptr<RenderPass>> m_renderPasses;
	std::vector<GeometryPass*> m_geometryPasses;
	RenderManager m_renderManager;
	std::shared_ptr<InstanceBuffer> m_instanceBuffer;
	std::shared_ptr<ParticleRenderData> m_particleData;
	std::unique_ptr<RenderTextureViews> m_renderTextureViews;
	std::unique_ptr<RenderStages> m_stages;
	const RenderPass* m_pShadowPass = nullptr; // render textures are drawn after it
	FoliagePass* m_pFoliagePass = nullptr;
	DecalPass* m_pDecalPass = nullptr;
	TerrainPass* m_pTerrainPass = nullptr;
	WaterPass* m_pWaterPass = nullptr;

	// of the render size
	std::vector<std::shared_ptr<BackBufferRenderTarget>> m_renderTargets;
	std::vector<std::shared_ptr<ShaderResourceViewMultiResource>> m_resourceViews;

	// only allocated while upscaled
	std::shared_ptr<ScaledRenderTarget> m_velocityTarget;
	std::shared_ptr<ShaderResourceView> m_velocityView;
};