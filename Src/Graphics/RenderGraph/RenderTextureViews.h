#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

class Graphics;
class Scene;
class CommandList;
class RenderPass;
class GeometryPass;
class PreDepthPass;
class GBufferPass;
class EmissivePass;
class TransparentPass;
class LightningPass;
class SkyboxPass;
class InstanceBuffer;
class RenderTexture;
class ViewPort;
class ShaderResourceView;
class ShaderResourceViewMultiResource;
class BackBufferRenderTarget;
class DepthStencilViewMultiResource;

// a second set of passes and targets, which draws the cameras of RenderTexture one after another into targets
// of its own and copies each result into its texture. No particles, debug lines or UI. Costs no GPU time without views
class RenderTextureViews
{
public:
	// the shadow map views are those of the main passes
	RenderTextureViews(Graphics& graphics, std::shared_ptr<ShaderResourceView> cascadeShadows, std::shared_ptr<ShaderResourceView> spotShadows, std::shared_ptr<ShaderResourceView> pointShadows, std::shared_ptr<ShaderResourceView> forwardPointShadows);

public:
	// kept until only this object holds it
	void AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture);

	// they get the same steps as the main passes, jobs are created once there is a view to draw
	const std::vector<GeometryPass*>& GetGeometryPasses() const;

	// releases dead textures, sizes the targets and initializes what the views of this frame need.
	// Has to be called on the open command list, outside of render passes, before GetMaxInstanceCount
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

	size_t GetMaxInstanceCount(const Scene& scene) const;

	void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene);

	// draws the views, after the shadow maps and before the main passes, which show the textures
	void Execute(Graphics& graphics, CommandList* commandList, Scene& scene);

private:
	// all passes which draw one view, in their order
	std::array<RenderPass*, 6> GetPasses(size_t view) const;

	void Resize(Graphics& graphics, unsigned int width, unsigned int height);

private:
	std::vector<std::shared_ptr<RenderTexture>> m_renderTextures;

	std::vector<std::shared_ptr<BackBufferRenderTarget>> m_renderTargets; // G-buffer, then the colour target
	std::shared_ptr<DepthStencilViewMultiResource> m_depthStencil;
	std::vector<std::shared_ptr<ShaderResourceViewMultiResource>> m_resourceViews;
	std::shared_ptr<ViewPort> m_viewPort;
	unsigned int m_width = 1;
	unsigned int m_height = 1;

	std::shared_ptr<PreDepthPass> m_preDepthPass;
	std::shared_ptr<GBufferPass> m_gBufferPass;
	std::shared_ptr<EmissivePass> m_emissivePass;
	std::shared_ptr<TransparentPass> m_transparentPass;
	std::vector<GeometryPass*> m_geometryPasses; // those above

	// one for each view, their constants can't be written again between draws
	std::vector<std::shared_ptr<LightningPass>> m_lightningPasses;
	std::vector<std::shared_ptr<SkyboxPass>> m_skyboxPasses;

	bool m_initialized = false;
};
