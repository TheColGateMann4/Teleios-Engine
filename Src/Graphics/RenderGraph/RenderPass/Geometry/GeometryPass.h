#pragma once
#include "Graphics/RenderGraph/RenderPass/RenderPass.h"
#include "Graphics/RenderGraph/RenderJob/GraphicsRenderData.h"
#include "Graphics/RenderGraph/RenderJob/RenderGraphicsGeometryJob.h"
#include "Graphics/Bindables/RasterizerState.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/RenderGraph/DrawStatistics.h"

class RenderJob;
class Material;
class InstanceBuffer;
struct CameraComponent;

class RootSignatureConstants;

class GeometryPass : public RenderPass
{
public:
	GeometryPass();

	virtual void Initialize(Graphics& graphics, Scene& scene);

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	// the camera which PrepareDraws and the draws see the scene through. Update takes the active one
	virtual void SetView(const CameraComponent& camera);

public: // Handling for pass specific bindables
	void AddBindable(std::shared_ptr<Bindable> bindable);
	void AddStaticBindable(const char* staticBindableName);
	const BindableContainer& GetBindableContainer() const;

public:  // enlisting and pushing jobs
	// every renderPass that will inherit will return its own wanted jobs, like "Albedo"
	virtual RenderJob::JobType GetWantedJob() const;

	// called by RenderManager to assign jobs that RenderPass enlisted for
	void AssignRenderData(GraphicsRenderData renderData);
	// drops instances whose scene index is flagged, and jobs which end up empty
	void RemoveRenderData(const std::vector<std::uint8_t>& removedIndices);

	// adds steps assigned since the last call to jobs of alike steps, creating jobs where needed
	virtual void InitializeJobs(Graphics& graphics, Pipeline& pipeline);

	RenderPassRasterizerStateOptions GetRasterizerOptions() const;

public: // drawing
	// whether the last PrepareDraws left anything to draw
	bool HasDraws() const;

	// upper bound of the indices PrepareDraws pushes
	virtual size_t GetMaxInstanceCount(const Scene& scene) const;

	// writes visible instances of all jobs into the instance buffer, before any pass of the frame is executed
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene);

	// for a pass which draws several views in a frame: PrepareDraws, kept as the draws of the view
	void PrepareViewDraws(InstanceBuffer& instanceBuffer, const Scene& scene, size_t view);

	// makes them the draws of the next Execute, once
	void UseViewDraws(size_t view);

	// adds jobs, and draws and instances of the last PrepareDraws
	virtual void AddStatistics(DrawStatistics& statistics) const;

protected:
	struct Draw
	{
		const RenderGraphicsGeometryJob* job;
		unsigned int firstInstance;
		unsigned int instanceCount;
	};

	void SetCameraTransformIndex(unsigned int cameraIndex);

	static void AddDrawStatistics(DrawStatistics& statistics, const std::vector<Draw>& draws);

	// draws of one view
	void AddDraws(InstanceBuffer& instanceBuffer, const Scene& scene, unsigned int cameraIndex, std::vector<Draw>& draws) const;

	// begins and ends the render pass even without draws, since that clears the targets
	void ExecuteDraws(Graphics& graphics, CommandList* commandList, const std::vector<Draw>& draws);

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

protected:
	std::shared_ptr<RootSignatureConstants> m_cameraRootConstant;
	std::shared_ptr<RootSignatureConstants> m_instanceRootConstant; // first instance of the current draw

	BindableContainer m_bindableContainer;

	std::vector<std::unique_ptr<RenderGraphicsGeometryJob>> m_jobs;

	// keys hold raw pointers, only unique while a step of the group is alive, so empty jobs are erased at once
	std::unordered_map<GeometryJobCache::Key, RenderGraphicsGeometryJob*, GeometryJobCache::KeyHash> m_jobsByKey;
	GeometryJobCache::Key m_scratchKey;
	std::vector<GraphicsRenderData> m_newRenderData; // assigned, but not in a job yet
	std::vector<Draw> m_draws;
	std::vector<std::vector<Draw>> m_offscreenDraws; // of PrepareViewDraws

	unsigned int m_currentCameraIndex = UINT_MAX;

	Material* currentlyBoundMaterial = nullptr;

	RenderPassRasterizerStateOptions m_rasterizerOptions = {};
};