#pragma once
#include "Includes/CppIncludes.h"
#include "RenderStage.h"
#include "Graphics/TargetSize.h"

class Graphics;
class CommandList;
class RenderTarget;
class BackBufferRenderTarget;
class DepthStencilViewBase;
class ShaderResourceViewMultiResource;

// what a pass of the application can read in a pixel shader
enum class PassInput
{
	Depth, // of the scene, at the render size
	Albedo, // rt0 of the G-buffer
	Material, // rt1
	Normals, // rt2, camera space stored as 0..1

	Count
};

// what the passes of one stage may read and write, see RenderPass::GetStageResources.
// Views stay valid through resizes. The states of everything here are put back after each pass of the application,
// so a pass only has to set those which it needs itself
class RenderPassResources
{
public:
	// what all stages share, owned by RenderStages
	struct Shared
	{
		Graphics* graphics = nullptr;
		std::array<std::shared_ptr<BackBufferRenderTarget>, 3> gBuffer;
		// of the render graph, which writes them again after a resize
		std::vector<std::shared_ptr<ShaderResourceViewMultiResource>>* resourceViews = nullptr;
		std::map<std::pair<PassInput, unsigned int>, std::shared_ptr<ShaderResourceViewMultiResource>> views;
	};

public:
	RenderPassResources(Shared& shared, RenderStage stage);

	RenderStage GetStage() const;

	// of the color target and of the view port which fits it
	TargetSize GetTargetSize() const;

	// what the stage draws into. Albedo for AfterGBuffer. The one of AfterUpscaling changes with the upscaler,
	// the targets of added passes are replaced then
	std::shared_ptr<RenderTarget> GetColorTarget() const;

	// only for AfterGBuffer: 0 albedo, 1 material, 2 normals
	std::shared_ptr<RenderTarget> GetGBufferTarget(unsigned int index) const;

	// the depth of the scene to draw against. Only for the stages of the render size
	std::shared_ptr<DepthStencilViewBase> GetDepthStencil() const;

	// a view for the register t<slot> of a pixel shader
	std::shared_ptr<ShaderResourceViewMultiResource> GetView(PassInput input, unsigned int slot) const;

	// has to be called outside of render passes, before the view of the input is read
	void SetReadable(CommandList* commandList, PassInput input) const;

private:
	Shared& m_shared;
	RenderStage m_stage;
};
