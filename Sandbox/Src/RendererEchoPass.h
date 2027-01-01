#pragma once
#include "Graphics/RenderGraph/RenderPass/Fullscreen/FullscreenPass.h"

class CachedConstantBuffer;
class ScaledRenderTarget;
class ShaderResourceView;

// a pass of the application which FullscreenEffectPass can't express, since it keeps a picture across frames:
// bright things leave a fading trail in the scene. Added at RenderStage::AfterScene
class RendererEchoPass : public FullscreenPass
{
public:
	RendererEchoPass(Graphics& graphics);
	virtual ~RendererEchoPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;
	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;
	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;
	virtual void OnResize(Graphics& graphics) override;
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

	virtual std::string GetName() const override;

public:
	// part of the trail which stays from one frame to the next
	void SetDecay(float decay);

private:
	// a picture of the size of the scene, and how the shader reads it
	struct Picture
	{
		std::shared_ptr<ScaledRenderTarget> target;
		std::shared_ptr<ShaderResourceView> view;
		std::shared_ptr<void> descriptor; // frees the slot of the view
	};

	void CreatePicture(Graphics& graphics, Picture& picture, unsigned int slot);
	void Copy(Graphics& graphics, CommandList* commandList, Picture& destination);

private:
	Picture m_current;
	Picture m_history;
	std::shared_ptr<CachedConstantBuffer> m_constants;
	float m_decay = 0.9f;
	bool m_hasHistory = false;
};
