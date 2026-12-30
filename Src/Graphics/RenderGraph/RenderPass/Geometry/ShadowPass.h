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

	virtual void OnResize(Graphics& graphics) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	// six views, one for each face of the shadow cube
	virtual size_t GetMaxInstanceCount() const override;

	// decides whether the shadow map is redrawn this frame
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;
	virtual void AddStatistics(DrawStatistics& statistics) const override;

	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	void SetActiveShadowCamera(const PointLightComponent& light, unsigned int stage);

private:
	static constexpr unsigned int faceCount = 6;

	std::array<std::vector<Draw>, faceCount> m_faceDraws;
	bool m_redraw = false;
	const unsigned int m_bufferCount; // every frame in flight redraws the shadow map once
	unsigned int m_framesLeftToUpdate = 0;
	Entity m_lastShadowLight; // the shadow map shows shadows of this light
	class DepthStencilViewCubeMultiResource* m_depthStencilViewCube = nullptr;
};