#pragma once
#include "GeometryPass.h"
#include "Ecs/Entity.h"

struct PointLightComponent;

class ShadowPass : public GeometryPass
{
public:
	ShadowPass(Graphics& graphics);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	void SetActiveShadowCamera(const PointLightComponent& light, unsigned int stage);

private:
	unsigned int m_framesLeftToUpdate = 0;
	Entity m_lastShadowLight; // the shadow map shows shadows of this light
	class DepthStencilViewCubeMultiResource* m_depthStencilViewCube = nullptr;
};