#pragma once
#include "GeometryPass.h"
class Graphics;

class VisibleDebugPass : public GeometryPass
{
public:
	VisibleDebugPass(Graphics& graphics);

public:
	virtual RenderJob::JobType GetWantedJob() const override;

	// the lines are drawn over the upscaled scene
	virtual void OnResize(Graphics& graphics) override;

	// the camera without jitter
	virtual void SetView(const CameraComponent& camera) override;
};