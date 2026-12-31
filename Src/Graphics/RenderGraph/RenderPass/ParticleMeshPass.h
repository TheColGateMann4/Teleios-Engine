#pragma once
#include "ParticleDrawPass.h"

class RootSignatureConstants;

// draws mesh particles, opaque or alpha tested, lit here. They write depth, but cast no shadows
class ParticleMeshPass : public ParticleDrawPass
{
public:
	ParticleMeshPass(Graphics& graphics, std::shared_ptr<ParticleRenderData> renderData);

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	std::shared_ptr<RootSignatureConstants> m_drawConstants;
};
