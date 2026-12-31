#pragma once
#include "FullscreenPass.h"

class GeometryPass;

// the depth of an upscaled scene at the output size, which the debug passes test against.
// Does nothing without upscaling or without anything for those passes to draw
class OutputDepthPass : public FullscreenPass
{
public:
	OutputDepthPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depthView, std::vector<const GeometryPass*> depthUsers);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	virtual void OnResize(Graphics& graphics) override;

	// only set when the pass draws
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

public: // Execution
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	std::shared_ptr<ShaderResourceViewMultiResource> m_depthView; // of the depth at the render size
	std::vector<const GeometryPass*> m_depthUsers;
};
