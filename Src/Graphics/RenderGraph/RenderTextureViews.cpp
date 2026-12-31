#include "RenderTextureViews.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Graphics/Bindables/ShaderResourceView.h"
#include "Graphics/Bindables/ViewPort.h"
#include "Graphics/Bindables/InstanceBuffer.h"

#include "RenderPass/Geometry/PreDepthPass.h"
#include "RenderPass/Geometry/GBufferPass.h"
#include "RenderPass/Geometry/EmissivePass.h"
#include "RenderPass/Geometry/TransparentPass.h"
#include "RenderPass/Fullscreen/LightningPass.h"
#include "RenderPass/Fullscreen/SkyBoxPass.h"

#include "Scene/Scene.h"
#include "Scene/RenderTextureView.h"
#include "Scene/SceneLimits.h"

#include "Macros/ErrorMacros.h"

RenderTextureViews::RenderTextureViews(Graphics& graphics, std::shared_ptr<ShaderResourceView> cascadeShadows, std::shared_ptr<ShaderResourceView> spotShadows, std::shared_ptr<ShaderResourceView> pointShadows, std::shared_ptr<ShaderResourceView> forwardPointShadows)
{
	const DirectX::XMFLOAT2 size = { static_cast<float>(m_width), static_cast<float>(m_height) };
	const DirectX::XMUINT2 targetSize = { m_width, m_height };

	// not shared through ResourceList, since its size changes
	m_viewPort = std::make_shared<ViewPort>(graphics, size);

	// three of the G-buffer and the colour, in the formats of the targets of the window
	const DXGI_FORMAT gBufferFormat = graphics.GetSwapChainBuffer()->GetFormat();

	for (unsigned int i = 0; i < 3; i++)
		m_renderTargets.push_back(std::make_shared<BackBufferRenderTarget>(graphics, gBufferFormat, targetSize));

	m_renderTargets.push_back(std::make_shared<BackBufferRenderTarget>(graphics, graphics.GetBackBuffer()->GetFormat(), targetSize));

	m_depthStencil = std::make_shared<DepthStencilViewMultiResource>(graphics, size);

	const std::shared_ptr<BackBufferRenderTarget>& colorTarget = m_renderTargets.at(3);

	for (unsigned int i = 0; i < 3; i++)
		m_resourceViews.push_back(std::make_shared<ShaderResourceViewMultiResource>(graphics, m_renderTargets.at(i).get(), i));

	m_resourceViews.push_back(std::make_shared<ShaderResourceViewMultiResource>(graphics, m_depthStencil.get(), 3));

	m_preDepthPass = std::make_shared<PreDepthPass>(graphics);
	m_preDepthPass->SetDepthStencilView(m_depthStencil, ResourceDataOperation::clear);
	m_preDepthPass->AddBindable(m_viewPort);

	m_gBufferPass = std::make_shared<GBufferPass>(graphics, m_viewPort);

	for (unsigned int i = 0; i < 3; i++)
		m_gBufferPass->AddRenderTarget(m_renderTargets.at(i), ResourceDataOperation::clear);

	m_gBufferPass->SetDepthStencilView(m_depthStencil);

	for (unsigned int view = 0; view < SceneLimits::maxRenderTextureViews; view++)
	{
		std::shared_ptr<LightningPass> lightningPass = std::make_shared<LightningPass>(graphics);
		lightningPass->SetViewPort(m_viewPort);
		lightningPass->AddRenderTarget(colorTarget);
		lightningPass->AddBindable(cascadeShadows);
		lightningPass->AddBindable(spotShadows);

		for (const auto& resourceView : m_resourceViews)
			lightningPass->AddBindable(resourceView);

		lightningPass->AddBindable(pointShadows);

		m_lightningPasses.push_back(std::move(lightningPass));

		std::shared_ptr<SkyboxPass> skyboxPass = std::make_shared<SkyboxPass>(graphics);
		skyboxPass->SetViewPort(m_viewPort);
		skyboxPass->AddRenderTarget(colorTarget);
		skyboxPass->SetDepthStencilView(m_depthStencil);

		m_skyboxPasses.push_back(std::move(skyboxPass));
	}

	m_emissivePass = std::make_shared<EmissivePass>(graphics);
	m_emissivePass->AddRenderTarget(colorTarget);
	m_emissivePass->SetDepthStencilView(m_depthStencil);
	m_emissivePass->AddBindable(m_viewPort);

	m_transparentPass = std::make_shared<TransparentPass>(graphics, m_viewPort);
	m_transparentPass->AddRenderTarget(colorTarget);
	m_transparentPass->SetDepthStencilView(m_depthStencil);
	m_transparentPass->AddBindable(std::move(cascadeShadows));
	m_transparentPass->AddBindable(std::move(spotShadows));
	m_transparentPass->AddBindable(std::move(forwardPointShadows));

	m_geometryPasses = { m_preDepthPass.get(), m_gBufferPass.get(), m_emissivePass.get(), m_transparentPass.get() };
}

void RenderTextureViews::AddRenderTexture(std::shared_ptr<RenderTexture> renderTexture)
{
	for (const auto& other : m_renderTextures)
	{
		// textures which nothing else holds are on their way out
		THROW_INTERNAL_ERROR_IF("All render textures have to be of one size", other.use_count() > 1 && (other->GetWidth() != renderTexture->GetWidth() || other->GetHeight() != renderTexture->GetHeight()));
	}

	m_renderTextures.push_back(std::move(renderTexture));
}

const std::vector<GeometryPass*>& RenderTextureViews::GetGeometryPasses() const
{
	return m_geometryPasses;
}

void RenderTextureViews::Prepare(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	std::erase_if(m_renderTextures, [&](std::shared_ptr<RenderTexture>& renderTexture)
		{
			if (renderTexture.use_count() > 1)
				return false;

			graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(renderTexture));

			return true;
		});

	// new textures, which materials may sample before a camera has drawn into them
	for (const auto& renderTexture : m_renderTextures)
		commandList->SetResourceState(graphics, renderTexture->GetTexture(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

	const unsigned int width = m_renderTextures.empty() ? 1 : m_renderTextures.front()->GetWidth();
	const unsigned int height = m_renderTextures.empty() ? 1 : m_renderTextures.front()->GetHeight();

	if (width != m_width || height != m_height)
		Resize(graphics, width, height);

	if (scene.GetRenderTextureViews().empty())
		return;

	Pipeline& pipeline = graphics.GetRenderer().GetPipeline();

	if (!m_initialized)
	{
		for (size_t view = 0; view < SceneLimits::maxRenderTextureViews; view++)
			for (RenderPass* pass : GetPasses(view))
			{
				// the geometry passes are the same for every view
				if (view != 0 && dynamic_cast<GeometryPass*>(pass))
					continue;

				pass->Initialize(graphics, scene);
				pass->InitializePassResources(graphics, pipeline, scene);
			}

		m_initialized = true;
	}

	// jobs of steps which were added since the last view
	for (GeometryPass* geometryPass : m_geometryPasses)
		geometryPass->InitializeJobs(graphics, pipeline);

	// copies, which have to be recorded before the first draw of the frame
	const std::vector<RenderTextureView>& views = scene.GetRenderTextureViews();

	for (size_t i = 0; i < views.size(); i++)
	{
		m_lightningPasses.at(i)->SetView(graphics, views[i].camera);
		m_skyboxPasses.at(i)->SetView(graphics, views[i].camera);
	}
}

size_t RenderTextureViews::GetMaxInstanceCount(const Scene& scene) const
{
	size_t count = 0;

	for (const GeometryPass* geometryPass : m_geometryPasses)
		count += geometryPass->GetMaxInstanceCount(scene);

	return count * scene.GetRenderTextureViews().size();
}

void RenderTextureViews::PrepareDraws(InstanceBuffer& instanceBuffer, const Scene& scene)
{
	const std::vector<RenderTextureView>& views = scene.GetRenderTextureViews();

	for (size_t i = 0; i < views.size(); i++)
		for (GeometryPass* geometryPass : m_geometryPasses)
		{
			geometryPass->SetView(views[i].camera);
			geometryPass->PrepareViewDraws(instanceBuffer, scene, i);
		}
}

void RenderTextureViews::Execute(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	const std::vector<RenderTextureView>& views = scene.GetRenderTextureViews();

	if (views.empty())
		return;

	CPUProfilerScope profilerScope(graphics.GetProfiler().GetCPUProfiler(), "Render textures");
	GPUProfiler& gpuProfiler = graphics.GetProfiler().GetGPUProfiler();

	gpuProfiler.BeginStep(graphics, commandList, "Render textures");

	for (size_t i = 0; i < views.size(); i++)
	{
		const RenderTextureView& view = views[i];

		BEGIN_COMMAND_LIST_EVENT(commandList, "Render texture view " + std::to_string(i));

		// lights are copied on the command list, so they hold for the draws which follow
		scene.UploadViewLighting(graphics, i);

		for (GeometryPass* geometryPass : m_geometryPasses)
		{
			geometryPass->SetView(view.camera);
			geometryPass->UseViewDraws(i);
		}

		for (RenderPass* pass : GetPasses(i))
		{
			pass->SetCorrectStates(graphics, commandList);
			pass->Execute(graphics, commandList, scene);
		}

		{
			RenderTarget* colorTarget = m_renderTargets.back().get();
			GraphicsTexture* target = view.texture->GetTexture();

			commandList->SetResourceState(graphics, colorTarget, D3D12_RESOURCE_STATE_COPY_SOURCE);
			commandList->SetResourceState(graphics, target, D3D12_RESOURCE_STATE_COPY_DEST);

			commandList->CopyResource(graphics, target->GetResource(), colorTarget->GetResource(graphics));

			commandList->SetResourceState(graphics, target, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		}

		END_COMMAND_LIST_EVENT(commandList);
	}

	// the main passes read the lights of the active camera
	scene.RestoreLighting(graphics);

	gpuProfiler.EndStep(graphics, commandList);
}

std::array<RenderPass*, 6> RenderTextureViews::GetPasses(size_t view) const
{
	return { { m_preDepthPass.get(), m_gBufferPass.get(), m_lightningPasses.at(view).get(), m_emissivePass.get(), m_skyboxPasses.at(view).get(), m_transparentPass.get() } };
}

void RenderTextureViews::Resize(Graphics& graphics, unsigned int width, unsigned int height)
{
	// frames in flight may still use the old targets and their descriptors
	graphics.WaitForSubmittedFrames();

	m_width = width;
	m_height = height;

	const DirectX::XMFLOAT2 size = { static_cast<float>(width), static_cast<float>(height) };

	for (const auto& renderTarget : m_renderTargets)
		renderTarget->Resize(graphics, { width, height });

	m_depthStencil->SetDimensions(size);
	m_depthStencil->Resize(graphics);

	for (const auto& resourceView : m_resourceViews)
		resourceView->RewriteDescriptors(graphics);

	m_viewPort->SetRequestedDimensions(size);
}
