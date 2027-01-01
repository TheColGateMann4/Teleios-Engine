#pragma once
#include "GeometryPass.h"

// adds the light which emissive surface shaders give off to the lit scene
class SurfaceEmissivePass : public GeometryPass
{
public:
	SurfaceEmissivePass(Graphics& graphics);

	virtual RenderJob::JobType GetWantedJob() const override;
};
