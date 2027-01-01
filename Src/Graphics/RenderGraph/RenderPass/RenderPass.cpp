#include "RenderPass.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/RenderGraph/RenderJob/RenderJob.h"

#include "Graphics/Core/Pix.h"
#include "Macros/ErrorMacros.h"

void RenderPass::Initialize(Graphics& graphics, Scene& scene)
{

}

void RenderPass::InitializePassResources(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{

}

void RenderPass::Update(Graphics& graphics, Pipeline& pipeline, Scene& scene)
{

}

void RenderPass::SubmitJobs(RenderManager& renderManager)
{

}

void RenderPass::OnResize(Graphics& graphics)
{

}

bool RenderPass::IsActive(const Graphics& graphics) const
{
	return true;
}

RenderPassResources& RenderPass::GetStageResources() const
{
	THROW_OBJECT_STATE_ERROR_IF("The pass isn't added to a stage", m_pStageResources == nullptr);

	return *m_pStageResources;
}

std::string RenderPass::GetName() const
{
	const std::string_view name = typeid(*this).name();

	return std::string(name.substr(name.find(' ') + 1)); // after "class " or "struct "
}

void RenderPass::ValidateStage(RenderStage stage) const
{

}

void RenderPass::AddRenderTarget(std::shared_ptr<RenderTarget> renderTarget, ResourceDataOperation loadop, ResourceDataOperation storeop)
{
	m_renderTargets.push_back({ renderTarget, loadop, storeop });
}

void RenderPass::SetDepthStencilView(std::shared_ptr<DepthStencilViewBase> depthStencil, ResourceDataOperation loadop, ResourceDataOperation storeop)
{
	m_depthStencil = { depthStencil, loadop, storeop };
}

void RenderPass::ReplaceRenderTarget(size_t index, std::shared_ptr<RenderTarget> renderTarget)
{
	m_renderTargets.at(index).resource = std::move(renderTarget);
}

const std::vector<RenderPass::RenderTargetData>& RenderPass::GetRenderTargets() const
{
	return m_renderTargets;
}

RenderPass::DepthStencilData RenderPass::GetDepthStencilView() const
{
	return m_depthStencil;
}

void RenderPass::SetCorrectStates(Graphics& graphics, CommandList* commandList)
{
	for (auto& renderTarget : m_renderTargets)
		commandList->SetResourceState(graphics, renderTarget.resource.get(), D3D12_RESOURCE_STATE_RENDER_TARGET);

	if (m_depthStencil.resource)
		commandList->SetAllResourcesStates(graphics, m_depthStencil.resource->GetResource(graphics), D3D12_RESOURCE_STATE_DEPTH_WRITE);
}

void RenderPass::Execute(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	START_CPU_EVENT(PIX_COLOR(0, 255, 0), typeid(*this).name() + 6);
	BEGIN_COMMAND_LIST_EVENT(commandList, typeid(*this).name() + 6); // + 6 skips "class " from type info literal

	ExecutePass(graphics, commandList, scene);

	END_COMMAND_LIST_EVENT(commandList);
	END_CPU_EVENT();
}