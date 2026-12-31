#pragma once
#include "FullscreenPass.h"
#include "Graphics/RenderGraph/BloomMipChain.h"
#include "Graphics/RenderGraph/PostProcessConstants.h"

// glow around the bright parts of the scene: a chain of ever smaller targets down and up again.
// PostProcessPass adds the result to the picture
class BloomPass : public FullscreenPass
{
public:
	BloomPass(Graphics& graphics);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

	// the targets change their states between the draws
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

	// of half of the size of the window, black until bloom is used
	std::shared_ptr<ShaderResourceView> GetResultView() const;

public: // Execution
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	void AddCommonBindables(Graphics& graphics, RenderGraphicsFullscreenStep& step);

	// sizes of the view ports and views of the targets, after their textures changed
	void UpdateViews(Graphics& graphics);

	void Draw(Graphics& graphics, CommandList* commandList, const RenderGraphicsFullscreenJob& job, unsigned int level, unsigned int sourceIndex, DirectX::XMUINT2 sourceSize, bool prefilter);

private:
	std::array<std::shared_ptr<ScaledRenderTarget>, BloomMipChain::maxLevels> m_targets;
	std::array<std::shared_ptr<ShaderResourceView>, BloomMipChain::maxLevels> m_targetViews;
	std::array<std::shared_ptr<ViewPort>, BloomMipChain::maxLevels> m_viewPorts;
	std::shared_ptr<ShaderResourceViewMultiResource> m_sceneView;
	RootSignatureConstants* m_pConstants = nullptr;

	// m_step and m_job of the base class draw downwards
	std::shared_ptr<RenderGraphicsFullscreenStep> m_upsampleStep;
	std::shared_ptr<RenderGraphicsFullscreenJob> m_upsampleJob;

	PostProcessConstants m_settings = {};
	float m_scatter = 0.0f;
	bool m_allocated = false;
};
