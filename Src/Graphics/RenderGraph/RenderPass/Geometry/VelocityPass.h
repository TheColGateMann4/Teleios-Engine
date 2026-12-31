#pragma once
#include "GeometryPass.h"

class ViewPort;

// writes the motion of meshes which moved over that of CameraVelocityPass, only on their visible pixels.
// Does nothing while the scene isn't upscaled
class VelocityPass : public GeometryPass
{
public:
	VelocityPass(Graphics& graphics);
	virtual ~VelocityPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	virtual size_t GetMaxInstanceCount(const Scene& scene) const override;

	// visible instances which moved
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;

	virtual void AddStatistics(DrawStatistics& statistics) const override;

	virtual bool IsActive(const Graphics& graphics) const override;

protected:
	// without the depth state and view port, which the passes differ in
	struct SharedState {};

	VelocityPass(Graphics& graphics, SharedState);
};
