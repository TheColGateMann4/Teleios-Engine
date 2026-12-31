#pragma once
#include "ParticleDrawPass.h"

class ShaderResourceViewMultiResource;

// blends billboards and trails over the scene with one draw. Depth is tested in the pixel shader, which also softens the edges
class ParticlePass : public ParticleDrawPass
{
public:
	ParticlePass(Graphics& graphics, std::shared_ptr<ParticleRenderData> renderData, std::shared_ptr<ShaderResourceViewMultiResource> depth);

	// the depth buffer is read, not bound
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	std::shared_ptr<ShaderResourceViewMultiResource> m_depth;
};
