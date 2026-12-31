#pragma once
#include "VelocityPass.h"

// motion of the view models, which also move when their transforms don't. Their depth goes into the front of the
// depth of the scene, so that the upscaler sees them. That depth has no other reader after this pass
class ViewModelVelocityPass : public VelocityPass
{
public:
	ViewModelVelocityPass(Graphics& graphics);

	// always the view model slot of the camera buffer
	virtual void SetView(const CameraComponent& camera) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	// all instances, as ViewModelPass
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;
};
