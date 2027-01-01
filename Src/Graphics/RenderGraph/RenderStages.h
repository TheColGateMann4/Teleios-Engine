#pragma once
#include "Includes/CppIncludes.h"
#include "ApplicationPasses.h"
#include "RenderPassResources.h"

class Graphics;
class Pipeline;
class Scene;
class CommandList;
class RenderTarget;

// the passes of the application inside of the render graph: initializes, updates and draws them
class RenderStages
{
public:
	// while the graph is built. Views which passes ask for are added to 'resourceViews'
	void Initialize(Graphics& graphics, std::array<std::shared_ptr<BackBufferRenderTarget>, 3> gBuffer, std::vector<std::shared_ptr<ShaderResourceViewMultiResource>>& resourceViews);

	// the stage runs after the first 'passCount' passes of the graph
	void SetPosition(RenderStage stage, size_t passCount);

	void Add(RenderStage stage, std::shared_ptr<RenderPass> pass);
	void Remove(const RenderPass& pass);

	// of the engine's passes, so that a pass can't add or remove from inside of them
	ApplicationPasses::Lock Lock();

	// initializes the passes which were added before the renderer was ready
	void InitializePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	// retires removed passes, initializes new ones and updates all
	void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	void OnResize(Graphics& graphics);

	// draws the stages which follow the first 'passCount' passes of the graph
	void Execute(Graphics& graphics, CommandList* commandList, Scene& scene, size_t passCount);

private:
	void InitializeNew(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	void ExecuteStage(Graphics& graphics, CommandList* commandList, Scene& scene, RenderStage stage);

private:
	static constexpr size_t stageCount = static_cast<size_t>(RenderStage::Count);

	ApplicationPasses m_passes;
	RenderPassResources::Shared m_shared;
	std::array<std::unique_ptr<RenderPassResources>, stageCount> m_resources;
	std::array<size_t, stageCount> m_positions = {};
	std::shared_ptr<RenderTarget> m_outputTarget; // of AfterUpscaling, as the targets of its passes have it
	bool m_isReady = false; // after the passes of the engine were initialized
};
