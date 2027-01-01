#pragma once
#include "GeometryPass.h"
#include "Scene/SceneLimits.h"
#include "Scene/Systems/LightSystem.h"
#include "Graphics/RenderGraph/RenderPass/TerrainPass.h"

class ViewPort;

// draws all shadow views of the scene into the shadow map arrays. A view is drawn again only if its matrices or a caster in it changed
class ShadowPass : public GeometryPass
{
public:
	ShadowPass(Graphics& graphics, std::shared_ptr<DepthStencilViewArray> pointShadows, std::shared_ptr<DepthStencilViewArray> cascadeShadows, std::shared_ptr<DepthStencilViewArray> spotShadows);

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// whose tiles are drawn into the maps too, after the meshes
	void SetTerrain(TerrainPass& terrain);

	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

	// the maps are moved to the depth state one by one, only when they are drawn to
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

	virtual RenderJob::JobType GetWantedJob() const override;

	virtual size_t GetMaxInstanceCount(const Scene& scene) const override;

	// decides which views are drawn this frame
	virtual void PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene) override;
	virtual void AddStatistics(DrawStatistics& statistics) const override;

	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// the slice becomes the target of the next render pass, which clears it
	void SetTarget(Graphics& graphics, CommandList* commandList, ShadowMapType type, unsigned int slice);

private:
	struct Target
	{
		std::shared_ptr<DepthStencilViewArray> depthStencil;
		std::shared_ptr<ViewPort> viewPort;
		unsigned int slices = 0;
	};

	std::array<Target, static_cast<size_t>(ShadowMapType::count)> m_targets;

	struct DrawnView
	{
		DirectX::XMFLOAT4X4 viewProjection = {};
		std::uint64_t revision = 0;
		std::uint64_t terrainStamp = 0;
	};

	// what each slice shows, by shadow camera slot
	std::array<std::optional<DrawnView>, SceneLimits::shadowCameraSlots> m_drawnViews;

	std::vector<size_t> m_redrawnViews; // indices into the shadow views of the scene
	std::vector<std::vector<Draw>> m_viewDraws; // parallel to m_redrawnViews
	std::vector<TerrainPass::ViewDraws> m_terrainDraws; // same
	TerrainPass* m_pTerrain = nullptr;
	bool m_isCleared = false; // maps which were never drawn to have to be cleared once too
};
