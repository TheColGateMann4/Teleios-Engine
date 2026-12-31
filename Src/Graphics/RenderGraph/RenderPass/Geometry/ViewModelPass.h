#pragma once
#include "GeometryPass.h"

class DepthStencilViewMultiResource;

// draws view models, lit in one pass, over the scene with a depth buffer of their own, so they never cut into walls.
// Costs no GPU memory or time without them
class ViewModelPass : public GeometryPass
{
public:
	ViewModelPass(Graphics& graphics);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// creates the depth buffer with the first jobs, whose pipeline states need its format
	virtual void InitializeJobs(Graphics& graphics, Pipeline& pipeline) override;

	// always the view model slot of the camera buffer, which follows the active camera
	virtual void SetView(const CameraComponent& camera) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	// all instances, the frustum of the camera has another field of view
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	std::shared_ptr<DepthStencilViewMultiResource> m_depthStencil;
};
