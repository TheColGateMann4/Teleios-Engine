#pragma once
#include "RenderPass.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Core/RootSignatureLayout.h"

class ParticleRenderData;
class RootSignature;
class GraphicsPipelineState;

// base of the passes which draw particles with their own pipeline state, without jobs and vertex buffers
class ParticleDrawPass : public RenderPass
{
public:
	ParticleDrawPass(std::shared_ptr<ParticleRenderData> renderData);
	virtual ~ParticleDrawPass() = default;

	// builds the root signature and pipeline state from the bindables
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	void AddBindable(std::shared_ptr<Bindable> bindable);

protected:
	// state which stays the same for all draws of the pass
	void Bind(Graphics& graphics, CommandList* commandList);

protected:
	std::shared_ptr<ParticleRenderData> m_renderData;
	BindableContainer m_bindableContainer;

	std::shared_ptr<RootSignature> m_rootSignature;
	std::shared_ptr<GraphicsPipelineState> m_pipelineState;
	RootSignatureLayout m_rootSignatureLayout;
};
