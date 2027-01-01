#include "SurfaceEmissivePass.h"

#include "Graphics/Bindables/DepthStencilState.h"
#include "Graphics/Bindables/BlendState.h"

SurfaceEmissivePass::SurfaceEmissivePass(Graphics& graphics)
{
	{
		BlendRenderTargetOptions target = {};
		target.SetDestBlend(BlendOperationValue::One);
		target.SetDestAlphaBlend(BlendOperationValue::One);
		target.SetSrcAlphaBlend(BlendOperationValue::Zero);

		BlendStateOptions options = {};
		options.SetRenderTargetOptions(target);

		AddBindable(BlendState::GetResource(graphics, options));
	}

	{
		// only where the surface is the visible one. Equal leaves out the holes of shaders which clip
		DepthStencilStateOptions options = {};
		options.SetDepthComparisonFunction(ComparisonFunction::Equal);
		options.SetDepthWriteMask(DepthWriteMask::Zero);

		AddBindable(DepthStencilState::GetResource(graphics, options));
	}
}

RenderJob::JobType SurfaceEmissivePass::GetWantedJob() const
{
	return RenderJob::JobType::SurfaceEmissive;
}
