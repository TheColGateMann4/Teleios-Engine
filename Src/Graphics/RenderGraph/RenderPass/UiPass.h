#pragma once
#include "RenderPass.h"

class Graphics;

// the interface of the game, at output size over the picture and below the one of the tools
class UiPass : public RenderPass
{
public:
	virtual bool IsActive(const Graphics& graphics) const override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;
};
