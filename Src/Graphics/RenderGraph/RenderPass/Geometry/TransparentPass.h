#pragma once
#include "GeometryPass.h"
#include "Graphics/RenderGraph/TransparentSorting.h"

class ViewPort;

// blends transparent meshes over the lit scene, far to near. They are lit here, and write no depth
class TransparentPass : public GeometryPass
{
public:
	// without a view port the one of the window is used
	TransparentPass(Graphics& graphics, std::shared_ptr<ViewPort> viewPort = nullptr);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual void SetView(const CameraComponent& camera) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	// sorts the visible instances of all jobs, one draw can't hold instances which others are between
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;

private:
	DirectX::XMFLOAT4X4 m_view = {}; // of the camera of SetView
	std::vector<TransparentSorting::Instance> m_sortedInstances; // kept to reuse the memory
	std::vector<TransparentSorting::Run> m_runs;
};
