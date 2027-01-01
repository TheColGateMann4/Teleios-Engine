#include "RenderPassResources.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Bindables/ShaderResourceView.h"
#include "Graphics/Resources/GraphicsTexture.h"

#include "Macros/ErrorMacros.h"

RenderPassResources::RenderPassResources(Shared& shared, RenderStage stage)
	:
	m_shared(shared),
	m_stage(stage)
{

}

RenderStage RenderPassResources::GetStage() const
{
	return m_stage;
}

TargetSize RenderPassResources::GetTargetSize() const
{
	return m_stage < RenderStage::AfterUpscaling ? TargetSize::Render : TargetSize::Output;
}

std::shared_ptr<RenderTarget> RenderPassResources::GetColorTarget() const
{
	Graphics& graphics = *m_shared.graphics;

	if (m_stage == RenderStage::AfterGBuffer)
		return m_shared.gBuffer[0];

	if (m_stage == RenderStage::AfterUpscaling)
		return graphics.GetOutputBuffer();

	if (m_stage == RenderStage::AfterPostProcess)
		return graphics.GetSwapChainBuffer();

	return graphics.GetBackBuffer();
}

std::shared_ptr<RenderTarget> RenderPassResources::GetGBufferTarget(unsigned int index) const
{
	THROW_OBJECT_STATE_ERROR_IF("The G-buffer can only be written by passes of the stage AfterGBuffer", m_stage != RenderStage::AfterGBuffer);
	THROW_INTERNAL_ERROR_IF("The G-buffer has three targets", index >= m_shared.gBuffer.size());

	return m_shared.gBuffer[index];
}

std::shared_ptr<DepthStencilViewBase> RenderPassResources::GetDepthStencil() const
{
	THROW_OBJECT_STATE_ERROR_IF("Stages of the output size have no depth to draw against", GetTargetSize() != TargetSize::Render);

	return m_shared.graphics->GetDepthStencil();
}

std::shared_ptr<ShaderResourceViewMultiResource> RenderPassResources::GetView(PassInput input, unsigned int slot) const
{
	THROW_INTERNAL_ERROR_IF("Unknown input of a pass", static_cast<unsigned int>(input) >= static_cast<unsigned int>(PassInput::Count));

	Graphics& graphics = *m_shared.graphics;
	std::shared_ptr<ShaderResourceViewMultiResource>& view = m_shared.views[{ input, slot }];

	if (!view)
	{
		view = input == PassInput::Depth
			? std::make_shared<ShaderResourceViewMultiResource>(graphics, graphics.GetDepthStencil().get(), slot)
			: std::make_shared<ShaderResourceViewMultiResource>(graphics, m_shared.gBuffer[static_cast<size_t>(input) - static_cast<size_t>(PassInput::Albedo)].get(), slot);

		view->Initialize(graphics);
		m_shared.resourceViews->push_back(view);
	}

	return view;
}

void RenderPassResources::SetReadable(CommandList* commandList, PassInput input) const
{
	Graphics& graphics = *m_shared.graphics;

	if (input == PassInput::Depth)
		commandList->SetAllResourcesStates(graphics, graphics.GetDepthStencil()->GetResource(graphics), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
	else
		commandList->SetResourceState(graphics, m_shared.gBuffer.at(static_cast<size_t>(input) - static_cast<size_t>(PassInput::Albedo)).get(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}
