#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Bindables/DepthStencilView.h"
#include "Graphics/RenderGraph/RenderJob/RenderJob.h"
#include "Graphics/RenderGraph/RenderStage.h"

class Graphics;
class RenderManager;
class Scene;
class CommandList;
class RenderManager;
class RenderPassResources;

enum class ResourceDataOperation : uint8_t
{
	keep,
	clear,
	discard
};

class RenderPass
{
public:
	struct RenderTargetData
	{
		std::shared_ptr<RenderTarget> resource;
		ResourceDataOperation loadOperation = ResourceDataOperation::keep;
		ResourceDataOperation storeOperation = ResourceDataOperation::keep;
	};

	struct DepthStencilData
	{
		std::shared_ptr<DepthStencilViewBase> resource;
		ResourceDataOperation loadOperation = ResourceDataOperation::keep;
		ResourceDataOperation storeOperation = ResourceDataOperation::keep;
	};

public: 
	// applications derive their own, see Renderer::AddPass
	virtual ~RenderPass() = default;

	// resource initialization for passes with their own work
	virtual void Initialize(Graphics& graphics, Scene& scene);
	virtual void InitializePassResources(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	virtual void SubmitJobs(RenderManager& renderManager);

	// the resources of the render and output size have new content, called while the GPU is idle
	virtual void OnResize(Graphics& graphics);

	// a pass which isn't is left out of the frame: no states, no execution, no timing
	virtual bool IsActive(const Graphics& graphics) const;

	// states of the targets above, passes with their own transitions override this
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList);

	// record jobs on command list
	void Execute(Graphics& graphics, CommandList* commandList, Scene& scene);

public: // Passes which an application adds with Renderer::AddPass
	// of the stage the pass was added to, from its initialization on. Throws for other passes
	RenderPassResources& GetStageResources() const;

	// shown in the Performance window. The class name by default
	virtual std::string GetName() const;

	// throws if the pass can't work at the stage
	virtual void ValidateStage(RenderStage stage) const;

public: // RenderTargets and DepthStecilViews
	void AddRenderTarget(std::shared_ptr<RenderTarget> renderTarget, ResourceDataOperation loadop = ResourceDataOperation::keep, ResourceDataOperation storeop = ResourceDataOperation::keep);
	void SetDepthStencilView(std::shared_ptr<DepthStencilViewBase> depthStencil, ResourceDataOperation loadop = ResourceDataOperation::keep, ResourceDataOperation storeop = ResourceDataOperation::keep);

	// keeps the load and store operations. Pipeline states aren't rebuilt, so the format has to be the same
	void ReplaceRenderTarget(size_t index, std::shared_ptr<RenderTarget> renderTarget);

	const std::vector<RenderTargetData>& GetRenderTargets() const;
	DepthStencilData GetDepthStencilView() const;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) = 0;

private:
	friend class ApplicationPasses;

	std::vector<RenderTargetData> m_renderTargets;
	DepthStencilData m_depthStencil;
	RenderPassResources* m_pStageResources = nullptr;
	bool m_wasAdded = false;
};
