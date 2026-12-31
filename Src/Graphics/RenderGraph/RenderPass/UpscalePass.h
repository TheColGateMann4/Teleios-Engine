#pragma once
#include "RenderPass.h"

class ScaledRenderTarget;
class GraphicsTexture;

// runs the upscaler of UpscalingSystem, from the targets of the render size into the output buffer
class UpscalePass : public RenderPass
{
public:
	UpscalePass(Graphics& graphics, std::shared_ptr<ScaledRenderTarget> velocity);
	UpscalePass(const UpscalePass&) = delete;
	virtual ~UpscalePass() = default;

	virtual bool IsActive(const Graphics& graphics) const override;

	// only the pass itself sets states
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// writes the exposure of the scene into the texture, if it changed
	void UpdateExposure(Graphics& graphics, CommandList* commandList, float exposure);

private:
	std::shared_ptr<ScaledRenderTarget> m_velocity;

	std::unique_ptr<GraphicsTexture> m_exposure; // 1x1
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pExposureViewHeap;
	float m_exposureValue = -1.0f; // nothing written yet
};
