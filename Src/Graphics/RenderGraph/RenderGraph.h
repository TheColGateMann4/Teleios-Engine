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
class ShaderResourceViewMultiResource;

class RenderGraph
{
public:
	void Initialize(Graphics& graphics);

	void InitializeJobs(Graphics& graphics, Pipeline& pipeline);

	void InitializePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	void UpdatePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	void OnResize(Graphics& graphics);

	// submits jobs that passes created
	void SubmitPassesJobs();

	void AssignNewJobsToPasses();

	// drops instances whose scene index is flagged
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);

	// builds the instance lists of the frame. Records copies, so it has to be outside of render passes
	void PrepareDraws(Graphics& graphics, CommandList* commandList, const Scene& scene);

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
	std::shared_ptr<BackBufferRenderTarget> m_rt0;
	std::shared_ptr<BackBufferRenderTarget> m_rt1;
	std::shared_ptr<BackBufferRenderTarget> m_rt2;
	std::shared_ptr<ShaderResourceViewMultiResource> m_rt0srv;
	std::shared_ptr<ShaderResourceViewMultiResource> m_rt1srv;
	std::shared_ptr<ShaderResourceViewMultiResource> m_rt2srv;
	std::shared_ptr<ShaderResourceViewMultiResource> m_depthsrv;
};