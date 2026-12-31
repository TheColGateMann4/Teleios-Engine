#pragma once
#include "GeometryPass.h"

class ViewPort;

class GBufferPass : public GeometryPass
{
public:
	// without a view port the one of the window is used
	GBufferPass(Graphics& graphics, std::shared_ptr<ViewPort> viewPort = nullptr);

	virtual RenderJob::JobType GetWantedJob() const override;
};