#pragma once
#include "RenderPass.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Core/RootSignatureLayout.h"

class DebugLineBuffer;
class RootSignature;
class GraphicsPipelineState;
class RootSignatureConstants;

// the lines of DebugDraw, one draw for each depth mode. After PostProcessPass into the swap chain, so that colors appear
// as they were given. Tested lines are hidden by the output depth
class DebugDrawPass : public RenderPass
{
public:
	DebugDrawPass(Graphics& graphics);
	virtual ~DebugDrawPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// uploads the lines of the frame
	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

	virtual bool IsActive(const Graphics& graphics) const override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	struct DrawState // of one depth mode
	{
		std::shared_ptr<GraphicsPipelineState> pipelineState;
		unsigned int firstVertex = 0;
		unsigned int vertexCount = 0;
	};

private:
	std::shared_ptr<DebugLineBuffer> m_lineBuffer;
	std::shared_ptr<RootSignatureConstants> m_constants;
	BindableContainer m_bindableContainer;

	std::shared_ptr<RootSignature> m_rootSignature;
	RootSignatureLayout m_rootSignatureLayout;

	DrawState m_states[2]; // by DebugDepth
};
