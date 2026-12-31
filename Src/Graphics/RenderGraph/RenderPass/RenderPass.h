#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Bindables/RenderTarget.h"
#include "Graphics/Bindables/DepthStencilView.h"
#include "Graphics/RenderGraph/RenderJob/RenderJob.h"

class Graphics;
class RenderManager;
class Scene;
class CommandList;
class RenderManager;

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
	std::vector<RenderTargetData> m_renderTargets;
	DepthStencilData m_depthStencil;
};
