#pragma once
#include "FullscreenPass.h"

// fills the velocity target with the motion of the camera, from the depth buffer.
// Does nothing while the scene isn't upscaled
class CameraVelocityPass : public FullscreenPass
{
public:
	// the view of the depth of the scene (t0). The target is set by the graph
	CameraVelocityPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depthView);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual bool IsActive(const Graphics& graphics) const override;

	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

private:
	std::shared_ptr<ShaderResourceViewMultiResource> m_depthView;
};
