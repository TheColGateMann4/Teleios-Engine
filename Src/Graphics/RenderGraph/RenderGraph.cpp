#include "RenderGraph.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/InstanceBuffer.h"
#include "Scene/SceneLimits.h"

#include "RenderPass/Geometry/PreDepthPass.h"
#include "RenderPass/Geometry/GBufferPass.h"
#include "RenderPass/Geometry/EmissivePass.h"
#include "RenderPass/Geometry/SurfaceEmissivePass.h"
#include "RenderPass/Geometry/ShadowPass.h"
#include "RenderPass/Geometry/TransparentPass.h"
#include "RenderPass/Geometry/ViewModelPass.h"
#include "RenderPass/Geometry/VelocityPass.h"
#include "RenderPass/Geometry/ViewModelVelocityPass.h"
#include "RenderPass/Fullscreen/CameraVelocityPass.h"
#include "RenderPass/FoliageVelocityPass.h"
#include "RenderPass/Fullscreen/PostProcessPass.h"
#include "RenderPass/Fullscreen/BloomPass.h"
#include "RenderPass/Fullscreen/AmbientOcclusionPass.h"
#include "RenderPass/Fullscreen/LightningPass.h"
#include "RenderPass/Fullscreen/OutputDepthPass.h"
#include "RenderPass/UpscalePass.h"
#include "RenderPass/Fullscreen/SkyBoxPass.h"
#include "RenderPass/GuiPass.h"
#include "RenderPass/DebugDrawPass.h"
#include "RenderPass/UiPass.h"
#include "RenderPass/ParticlePass.h"
#include "RenderPass/DecalPass.h"
#include "RenderPass/FoliagePass.h"
#include "RenderPass/TerrainPass.h"
#include "RenderPass/ParticleMeshPass.h"
#include "RenderPass/WaterPass.h"
#include "ParticleRenderData.h"
#include "RenderTextureViews.h"
#include "RenderStages.h"
#include "RenderPass/Geometry/OccludedDebugPass.h"
#include "RenderPass/Geometry/VisibleDebugPass.h"

#include "Graphics/Bindables/ViewPort.h"
#include "Graphics/Bindables/ShaderResourceView.h"

RenderGraph::RenderGraph() = default;
RenderGraph::~RenderGraph() = default;

void RenderGraph::Initialize(Graphics& graphics)
{
	// passes of the application, which run between those below
	m_stages = std::make_unique<RenderStages>();

	{
		std::shared_ptr<PreDepthPass> preDepthPass = std::make_shared<PreDepthPass>(graphics);
		preDepthPass->SetDepthStencilView(graphics.GetDepthStencil(), ResourceDataOperation::clear);
		preDepthPass->AddBindable(ViewPort::GetResource(graphics));

		AddRenderPass(preDepthPass);
	}

	std::shared_ptr<DepthStencilViewArray> pointShadows = std::make_shared<DepthStencilViewArray>(graphics, SceneLimits::pointShadowResolution, 6 * SceneLimits::maxPointShadows);
	std::shared_ptr<DepthStencilViewArray> cascadeShadows = std::make_shared<DepthStencilViewArray>(graphics, SceneLimits::cascadeResolution, SceneLimits::cascadeCount);
	std::shared_ptr<DepthStencilViewArray> spotShadows = std::make_shared<DepthStencilViewArray>(graphics, SceneLimits::spotShadowResolution, SceneLimits::maxSpotShadows);

	// kept, as the terrain pass is given to it further down
	std::shared_ptr<ShadowPass> shadowPass = std::make_shared<ShadowPass>(graphics, pointShadows, cascadeShadows, spotShadows);
	m_pShadowPass = shadowPass.get();

	AddRenderPass(shadowPass);

	// material values, which don't need the range of the scene target
	const DXGI_FORMAT gBufferFormat = graphics.GetSwapChainBuffer()->GetFormat();
	std::shared_ptr<BackBufferRenderTarget> rt0 = std::make_shared<BackBufferRenderTarget>(graphics, gBufferFormat);
	std::shared_ptr<BackBufferRenderTarget> rt1 = std::make_shared<BackBufferRenderTarget>(graphics, gBufferFormat);
	std::shared_ptr<BackBufferRenderTarget> rt2 = std::make_shared<BackBufferRenderTarget>(graphics, gBufferFormat);
	{
		std::shared_ptr<GBufferPass> geometryPass = std::make_shared<GBufferPass>(graphics);
		geometryPass->AddRenderTarget(rt0, ResourceDataOperation::clear);
		geometryPass->AddRenderTarget(rt1, ResourceDataOperation::clear);
		geometryPass->AddRenderTarget(rt2, ResourceDataOperation::clear);
		geometryPass->SetDepthStencilView(graphics.GetDepthStencil());
	
		AddRenderPass(geometryPass);
	}

	std::shared_ptr<ShaderResourceViewMultiResource> depthsrv = std::make_shared<ShaderResourceViewMultiResource>(graphics, graphics.GetDepthStencil().get(), 3);

	// into the same targets, with a depth test of its own. Before the decals, which paint onto it
	{
		std::shared_ptr<TerrainPass> terrainPass = std::make_shared<TerrainPass>(graphics);
		terrainPass->AddRenderTarget(rt0);
		terrainPass->AddRenderTarget(rt1);
		terrainPass->AddRenderTarget(rt2);
		terrainPass->SetDepthStencilView(graphics.GetDepthStencil());
		m_pTerrainPass = terrainPass.get();
		shadowPass->SetTerrain(*terrainPass);

		AddRenderPass(terrainPass);
	}

	// onto the meshes and the terrain, so before the foliage
	{
		std::shared_ptr<DecalPass> decalPass = std::make_shared<DecalPass>(graphics, depthsrv);
		decalPass->AddRenderTarget(rt0);
		decalPass->AddRenderTarget(rt2);
		m_pDecalPass = decalPass.get();

		AddRenderPass(decalPass);
	}

	// into the same targets, but with a depth test of its own, so it needs no depth draw
	{
		std::shared_ptr<FoliagePass> foliagePass = std::make_shared<FoliagePass>(graphics);
		foliagePass->AddRenderTarget(rt0);
		foliagePass->AddRenderTarget(rt1);
		foliagePass->AddRenderTarget(rt2);
		foliagePass->SetDepthStencilView(graphics.GetDepthStencil());
		m_pFoliagePass = foliagePass.get();

		AddRenderPass(foliagePass);
	}

	m_stages->SetPosition(RenderStage::AfterGBuffer, m_renderPasses.size());
	m_stages->Initialize(graphics, { rt0, rt1, rt2 }, m_resourceViews);

	std::shared_ptr<ShaderResourceViewMultiResource> rt0srv = std::make_shared<ShaderResourceViewMultiResource>(graphics, rt0.get(), 0);
	std::shared_ptr<ShaderResourceViewMultiResource> rt1srv = std::make_shared<ShaderResourceViewMultiResource>(graphics, rt1.get(), 1);
	std::shared_ptr<ShaderResourceViewMultiResource> rt2srv = std::make_shared<ShaderResourceViewMultiResource>(graphics, rt2.get(), 2);
	// space 1 are the registers of Lighting.hlsli, the point cubes are at t4 of LightningPass
	std::shared_ptr<ShaderResourceView> cascadeShadowsSrv = std::make_shared<ShaderResourceView>(graphics, cascadeShadows->GetResource(graphics), 0, 3, TextureViewType::Texture2DArray, 1);
	std::shared_ptr<ShaderResourceView> spotShadowsSrv = std::make_shared<ShaderResourceView>(graphics, spotShadows->GetResource(graphics), 0, 4, TextureViewType::Texture2DArray, 1);
	std::shared_ptr<ShaderResourceView> pointShadowsSrv = std::make_shared<ShaderResourceView>(graphics, pointShadows->GetResource(graphics), 0, 4, TextureViewType::CubeArray);

	// the shadow maps are not here, their size doesn't follow the window
	m_renderTargets = { rt0, rt1, rt2 };
	m_resourceViews = { rt0srv, rt1srv, rt2srv, depthsrv };

	std::shared_ptr<AmbientOcclusionPass> ambientOcclusionPass = std::make_shared<AmbientOcclusionPass>(graphics, rt2srv, depthsrv);
	AddRenderPass(ambientOcclusionPass);

	{
		std::shared_ptr<LightningPass> lightningPass = std::make_shared<LightningPass>(graphics);
		lightningPass->AddRenderTarget(graphics.GetBackBuffer());
		lightningPass->AddBindable(cascadeShadowsSrv);
		lightningPass->AddBindable(spotShadowsSrv);
		lightningPass->AddBindable(rt0srv);
		lightningPass->AddBindable(rt1srv);
		lightningPass->AddBindable(rt2srv);
		lightningPass->AddBindable(depthsrv);
		lightningPass->AddBindable(pointShadowsSrv);
		lightningPass->SetAmbientOcclusion(ambientOcclusionPass->GetResultView());

		AddRenderPass(lightningPass);
	}

	{
		std::shared_ptr<EmissivePass> emissivePass = std::make_shared<EmissivePass>(graphics);
		emissivePass->AddRenderTarget(graphics.GetBackBuffer());
		emissivePass->SetDepthStencilView(graphics.GetDepthStencil());
		emissivePass->AddBindable(ViewPort::GetResource(graphics));

		AddRenderPass(emissivePass);
	}

	{
		std::shared_ptr<SurfaceEmissivePass> surfaceEmissivePass = std::make_shared<SurfaceEmissivePass>(graphics);
		surfaceEmissivePass->AddRenderTarget(graphics.GetBackBuffer());
		surfaceEmissivePass->SetDepthStencilView(graphics.GetDepthStencil());
		surfaceEmissivePass->AddBindable(ViewPort::GetResource(graphics));

		AddRenderPass(surfaceEmissivePass);
	}

	{
		std::shared_ptr<SkyboxPass> skyBoxPass = std::make_shared<SkyboxPass>(graphics);
		skyBoxPass->AddRenderTarget(graphics.GetBackBuffer());
		skyBoxPass->SetDepthStencilView(graphics.GetDepthStencil());
		AddRenderPass(skyBoxPass);
	}

	m_particleData = std::make_shared<ParticleRenderData>(graphics);
	std::shared_ptr<ShaderResourceView> forwardPointShadowsSrv = std::make_shared<ShaderResourceView>(graphics, pointShadows->GetResource(graphics), 0, 5, TextureViewType::CubeArray, 1);

	// opaque, so before everything which is blended
	{
		std::shared_ptr<ParticleMeshPass> particleMeshPass = std::make_shared<ParticleMeshPass>(graphics, m_particleData);
		particleMeshPass->AddRenderTarget(graphics.GetBackBuffer());
		particleMeshPass->SetDepthStencilView(graphics.GetDepthStencil());
		particleMeshPass->AddBindable(cascadeShadowsSrv);
		particleMeshPass->AddBindable(spotShadowsSrv);
		particleMeshPass->AddBindable(forwardPointShadowsSrv);

		AddRenderPass(particleMeshPass);
	}

	m_stages->SetPosition(RenderStage::AfterOpaque, m_renderPasses.size());

	// over everything which is opaque, so that it can be refracted, and before what is blended
	{
		std::shared_ptr<WaterPass> waterPass = std::make_shared<WaterPass>(graphics, graphics.GetBackBuffer(), depthsrv);
		waterPass->SetDepthStencilView(graphics.GetDepthStencil());
		waterPass->AddBindable(cascadeShadowsSrv);
		waterPass->AddBindable(spotShadowsSrv);
		waterPass->AddBindable(forwardPointShadowsSrv);
		m_pWaterPass = waterPass.get();

		AddRenderPass(waterPass);
	}

	// after the sky, which transparent surfaces are blended over. The shadow maps are still readable from LightningPass
	{
		std::shared_ptr<TransparentPass> transparentPass = std::make_shared<TransparentPass>(graphics);
		transparentPass->AddRenderTarget(graphics.GetBackBuffer());
		transparentPass->SetDepthStencilView(graphics.GetDepthStencil());
		transparentPass->AddBindable(cascadeShadowsSrv);
		transparentPass->AddBindable(spotShadowsSrv);
		transparentPass->AddBindable(forwardPointShadowsSrv);

		AddRenderPass(transparentPass);
	}

	{
		std::shared_ptr<ParticlePass> particlePass = std::make_shared<ParticlePass>(graphics, m_particleData, depthsrv);
		particlePass->AddRenderTarget(graphics.GetBackBuffer());
		particlePass->AddBindable(cascadeShadowsSrv);
		particlePass->AddBindable(spotShadowsSrv);
		particlePass->AddBindable(forwardPointShadowsSrv);

		AddRenderPass(particlePass);
	}

	// over everything of the scene, debug lines still come after
	{
		std::shared_ptr<ViewModelPass> viewModelPass = std::make_shared<ViewModelPass>(graphics);
		viewModelPass->AddRenderTarget(graphics.GetBackBuffer());
		viewModelPass->AddBindable(cascadeShadowsSrv);
		viewModelPass->AddBindable(spotShadowsSrv);
		viewModelPass->AddBindable(forwardPointShadowsSrv);

		AddRenderPass(viewModelPass);
	}

	m_stages->SetPosition(RenderStage::AfterScene, m_renderPasses.size());

	m_renderTextureViews = std::make_unique<RenderTextureViews>(graphics, cascadeShadowsSrv, spotShadowsSrv, pointShadowsSrv, forwardPointShadowsSrv);

	// the debug passes are added further down, but the depth pass has to know whether they draw
	std::shared_ptr<VisibleDebugPass> visibleDebugPass = std::make_shared<VisibleDebugPass>(graphics);
	std::shared_ptr<OccludedDebugPass> occludedDebugPass = std::make_shared<OccludedDebugPass>(graphics);

	AddRenderPass(std::make_shared<OutputDepthPass>(graphics, depthsrv, std::vector<const GeometryPass*>{ visibleDebugPass.get(), occludedDebugPass.get() }));

	// motion vectors of an upscaled scene. They are written last, since view models replace depth of the scene
	m_velocityTarget = std::make_shared<ScaledRenderTarget>(graphics, DXGI_FORMAT_R16G16_FLOAT, 0);
	m_velocityView = std::make_shared<ShaderResourceView>(graphics, m_velocityTarget->GetTexture(), 0);
	{
		std::shared_ptr<ShaderResourceViewMultiResource> velocityDepthSrv = std::make_shared<ShaderResourceViewMultiResource>(graphics, graphics.GetDepthStencil().get(), 0);
		m_resourceViews.push_back(velocityDepthSrv);

		std::shared_ptr<CameraVelocityPass> cameraVelocityPass = std::make_shared<CameraVelocityPass>(graphics, std::move(velocityDepthSrv));
		cameraVelocityPass->AddRenderTarget(m_velocityTarget, ResourceDataOperation::discard);
		AddRenderPass(cameraVelocityPass);

		std::shared_ptr<VelocityPass> velocityPass = std::make_shared<VelocityPass>(graphics);
		velocityPass->AddRenderTarget(m_velocityTarget);
		velocityPass->SetDepthStencilView(graphics.GetDepthStencil());
		AddRenderPass(velocityPass);

		std::shared_ptr<FoliageVelocityPass> foliageVelocityPass = std::make_shared<FoliageVelocityPass>(graphics, *m_pFoliagePass);
		foliageVelocityPass->AddRenderTarget(m_velocityTarget);
		foliageVelocityPass->SetDepthStencilView(graphics.GetDepthStencil());
		AddRenderPass(foliageVelocityPass);

		std::shared_ptr<ViewModelVelocityPass> viewModelVelocityPass = std::make_shared<ViewModelVelocityPass>(graphics);
		viewModelVelocityPass->AddRenderTarget(m_velocityTarget);
		viewModelVelocityPass->SetDepthStencilView(graphics.GetDepthStencil());
		AddRenderPass(viewModelVelocityPass);
	}

	AddRenderPass(std::make_shared<UpscalePass>(graphics, m_velocityTarget));

	m_stages->SetPosition(RenderStage::AfterUpscaling, m_renderPasses.size());

	// before the debug passes, so that their lines don't glow
	std::shared_ptr<BloomPass> bloomPass = std::make_shared<BloomPass>(graphics);
	AddRenderPass(bloomPass);

	{
		visibleDebugPass->AddRenderTarget(graphics.GetOutputBuffer());
		visibleDebugPass->SetDepthStencilView(graphics.GetOutputDepthStencil());

		AddRenderPass(visibleDebugPass);
	}

	{
		occludedDebugPass->AddRenderTarget(graphics.GetOutputBuffer());
		occludedDebugPass->SetDepthStencilView(graphics.GetOutputDepthStencil());

		AddRenderPass(occludedDebugPass);
	}

	{
		std::shared_ptr<PostProcessPass> postProcessPass = std::make_shared<PostProcessPass>(graphics, bloomPass->GetResultView());
		postProcessPass->AddRenderTarget(graphics.GetSwapChainBuffer(), ResourceDataOperation::discard);
		AddRenderPass(postProcessPass);
	}

	m_stages->SetPosition(RenderStage::AfterPostProcess, m_renderPasses.size());

	// after post processing, which would change the colors of the lines
	{
		std::shared_ptr<DebugDrawPass> debugDrawPass = std::make_shared<DebugDrawPass>(graphics);
		debugDrawPass->AddRenderTarget(graphics.GetSwapChainBuffer());
		debugDrawPass->SetDepthStencilView(graphics.GetOutputDepthStencil());
		AddRenderPass(debugDrawPass);
	}

	{
		std::shared_ptr<UiPass> uiPass = std::make_shared<UiPass>();
		uiPass->AddRenderTarget(graphics.GetSwapChainBuffer());
		AddRenderPass(uiPass);
	}

	{
		std::shared_ptr<GuiPass> guiPass = std::make_shared<GuiPass>(graphics);
		guiPass->AddRenderTarget(graphics.GetSwapChainBuffer());
		AddRenderPass(guiPass);
	}
}

void RenderGraph::InitializeJobs(Graphics& graphics, Pipeline& pipeline)
{
	for (auto& geometryPass : m_geometryPasses)
		geometryPass->InitializeJobs(graphics, pipeline);
}

void RenderGraph::InitializePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	// before passes resolve their static bindables
	m_instanceBuffer = std::make_shared<InstanceBuffer>(graphics);
	pipeline.AddStaticResource("instanceBuffer", m_instanceBuffer);

	m_particleData->Initialize(graphics, pipeline);

	m_velocityView->Initialize(graphics);

	for (auto& renderPass : m_renderPasses)
	{
		renderPass->Initialize(graphics, scene);
		renderPass->InitializePassResources(graphics, pipeline, scene);
	}

	m_pTerrainPass->InitializeShadows(graphics, *m_pShadowPass);

	m_stages->InitializePasses(graphics, pipeline, scene);
}

void RenderGraph::UpdatePasses(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	{
		const ApplicationPasses::Lock lock = m_stages->Lock();

		for (auto& renderPass : m_renderPasses)
			renderPass->Update(graphics, pipeline, scene);
	}

	m_stages->Update(graphics, pipeline, scene);
}

void RenderGraph::PrepareParticles(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{
	m_particleData->Prepare(graphics, pipeline, scene);
}

void RenderGraph::OnResize(Graphics& graphics)
{
	for (auto& renderTarget : m_renderTargets)
		renderTarget->Resize(graphics);

	for (auto& resourceView : m_resourceViews)
		resourceView->RewriteDescriptors(graphics);

	graphics.IsUpscaled() ? m_velocityTarget->Allocate(graphics) : m_velocityTarget->Release(graphics);
	m_velocityView->Initialize(graphics);

	for (auto& renderPass : m_renderPasses)
		renderPass->OnResize(graphics);

	m_stages->OnResize(graphics);
}

void RenderGraph::SubmitPassesJobs()
{
	for (auto& renderPass : m_renderPasses)
		renderPass->SubmitJobs(GetRenderManager());
}

void RenderGraph::AssignNewJobsToPasses()
{
	std::vector<GeometryPass*> geometryPasses = m_geometryPasses;
	geometryPasses.insert(geometryPasses.end(), m_renderTextureViews->GetGeometryPasses().begin(), m_renderTextureViews->GetGeometryPasses().end());

	m_renderManager.AssignNewJobsToPasses(geometryPasses);
}

void RenderGraph::Execute(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	CPUProfiler& cpuProfiler = graphics.GetProfiler().GetCPUProfiler();
	GPUProfiler& gpuProfiler = graphics.GetProfiler().GetGPUProfiler();

	const ApplicationPasses::Lock lock = m_stages->Lock();

	for (size_t i = 0; i < m_renderPasses.size(); i++)
	{
		m_stages->Execute(graphics, commandList, scene, i);

		RenderPass& pass = *m_renderPasses[i];

		if (!pass.IsActive(graphics))
			continue;

		const char* passName = typeid(pass).name() + 6; // + 6 skips "class " from type info literal

		CPUProfilerScope profilerScope(cpuProfiler, passName);
		gpuProfiler.BeginStep(graphics, commandList, passName);

		pass.SetCorrectStates(graphics, commandList);
		pass.Execute(graphics, commandList, scene);

		gpuProfiler.EndStep(graphics, commandList);

		if (&pass == m_pShadowPass)
			m_renderTextureViews->Execute(graphics, commandList, scene);
	}
}

void RenderGraph::RemoveRenderData(const std::vector<std::uint8_t>& removedIndices)
{
	for (auto& geometryPass : m_geometryPasses)
		geometryPass->RemoveRenderData(removedIndices);

	for (GeometryPass* geometryPass : m_renderTextureViews->GetGeometryPasses())
		geometryPass->RemoveRenderData(removedIndices);

	m_renderManager.RemoveRenderData(removedIndices);
}

void RenderGraph::PrepareDraws(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	m_renderTextureViews->Prepare(graphics, commandList, scene);

	m_pDecalPass->Prepare(graphics, commandList, scene);
	m_pFoliagePass->Prepare(graphics, commandList, scene);
	m_pWaterPass->Prepare(graphics, commandList, scene);
	// before the shadow pass, which asks for its nodes below
	m_pTerrainPass->Prepare(graphics, commandList, scene);

	size_t maxInstances = m_renderTextureViews->GetMaxInstanceCount(scene);

	for (const auto& geometryPass : m_geometryPasses)
		maxInstances += geometryPass->GetMaxInstanceCount(scene);

	m_instanceBuffer->Begin(graphics, maxInstances);

	for (auto& geometryPass : m_geometryPasses)
		geometryPass->PrepareDraws(*m_instanceBuffer, scene);

	m_renderTextureViews->PrepareDraws(*m_instanceBuffer, scene);

	m_instanceBuffer->End(graphics, commandList);
	m_pTerrainPass->FinishPrepare(graphics, commandList);
}

void RenderGraph::AddPass(RenderStage stage, std::shared_ptr<RenderPass> renderPass)
{
	m_stages->Add(stage, std::move(renderPass));
}

void RenderGraph::RemovePass(const RenderPass& renderPass)
{
	m_stages->Remove(renderPass);
}

void RenderGraph::AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture)
{
	m_renderTextureViews->AddRenderTexture(std::move(renderTexture));
}

RenderManager& RenderGraph::GetRenderManager()
{
	return m_renderManager;
}

GraphicsTexture* RenderGraph::GetVelocityTexture() const
{
	return m_velocityTarget->GetTexture();
}

const TerrainStatistics& RenderGraph::GetTerrainStatistics() const
{
	return m_pTerrainPass->GetStatistics();
}

DrawStatistics RenderGraph::GetDrawStatistics() const
{
	DrawStatistics statistics;

	for (const GeometryPass* geometryPass : m_geometryPasses)
		geometryPass->AddStatistics(statistics);

	return statistics;
}

void RenderGraph::AddRenderPass(std::shared_ptr<RenderPass> renderPass)
{
	if (GeometryPass* geometryPass = dynamic_cast<GeometryPass*>(renderPass.get()))
		m_geometryPasses.push_back(geometryPass);

	m_renderPasses.push_back(renderPass);
}