#pragma once
#include "FullscreenPass.h"
#include "Graphics/RenderGraph/AmbientOcclusionConstants.h"

// part of the ambient light which arrives at each surface of the G-buffer, at half of the size of the window.
// LightningPass of the main picture reads the result
class AmbientOcclusionPass : public FullscreenPass
{
public:
	// views of the G-buffer normal (t2) and of the depth (t3)
	AmbientOcclusionPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> normalView, std::shared_ptr<ShaderResourceViewMultiResource> depthView);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

	// the targets change their states between the draws
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

	// R: occlusion, G: view depth. 1x1 while the effect is off
	std::shared_ptr<ShaderResourceView> GetResultView() const;

public: // Execution
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	void AddCommonBindables(Graphics& graphics, RenderGraphicsFullscreenStep& step);

	// sizes of the view port and views of the targets, after their textures changed
	void UpdateViews(Graphics& graphics);

	void Draw(Graphics& graphics, CommandList* commandList, const RenderGraphicsFullscreenJob& job, unsigned int target, unsigned int sourceIndex, DirectX::XMFLOAT2 direction);

private:
	// the result, and the one between the two directions of the blur
	std::array<std::shared_ptr<ScaledRenderTarget>, 2> m_targets;
	std::array<std::shared_ptr<ShaderResourceView>, 2> m_targetViews;
	std::shared_ptr<ViewPort> m_halfViewPort;
	std::shared_ptr<ShaderResourceViewMultiResource> m_normalView;
	std::shared_ptr<ShaderResourceViewMultiResource> m_depthView;
	RootSignatureConstants* m_pConstants = nullptr;

	// m_step and m_job of the base class compute the occlusion
	std::shared_ptr<RenderGraphicsFullscreenStep> m_blurStep;
	std::shared_ptr<RenderGraphicsFullscreenJob> m_blurJob;

	AmbientOcclusionConstants m_settings = {};
	DirectX::XMFLOAT4X4 m_projection = {};
	bool m_allocated = false;
};
