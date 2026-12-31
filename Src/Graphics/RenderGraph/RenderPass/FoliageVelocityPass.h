#pragma once
#include "FoliagePass.h"

// writes the motion which the wind gives to foliage, with the draws of FoliagePass and depth test against them.
// Does nothing while the scene isn't upscaled
class FoliageVelocityPass : public RenderPass
{
public:
	// 'foliage' has to outlive the pass and to prepare its draws first
	FoliageVelocityPass(Graphics& graphics, FoliagePass& foliage);
	virtual ~FoliageVelocityPass() = default;

	// builds the root signature and pipeline state, the targets have to be set before
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual bool IsActive(const Graphics& graphics) const override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	FoliagePass* m_pFoliage = nullptr;
	FoliagePass::DrawState m_state;
};
