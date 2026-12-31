#pragma once
#include "FullscreenPass.h"
#include "Graphics/RenderGraph/PostProcessConstants.h"

// copies the scene to the swap chain: exposure, colour grading, tone mapping and vignette
class PostProcessPass : public FullscreenPass
{
public:
	PostProcessPass(Graphics& graphics);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

protected:
	virtual void PreDraw(Graphics& graphics, CommandList* commandList) override;
	virtual void PostDraw(Graphics& graphics, CommandList* commandList) override;

private:
	void UpdateConstants(Graphics& graphics, const PostProcessSettings& settings);

private:
	std::shared_ptr<ShaderResourceViewMultiResource> m_sceneView;
	CachedConstantBuffer* m_pConstantBuffer = nullptr;
	PostProcessConstants m_constants = {}; // as they were last uploaded
};
