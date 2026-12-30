#include "RenderGraphicsStep.h"

#include "Macros/ErrorMacros.h"

RenderGraphicsStep::RenderGraphicsStep()
	:
	RenderStep()
{

}

RenderGraphicsStep::RenderGraphicsStep(const std::string& name)
	:
	RenderStep(name)
{

}

void RenderGraphicsStep::AddStaticBindable(const char* bindableName)
{
	m_bindableContainer.AddStaticBindable(bindableName);
}

void RenderGraphicsStep::SetAttributeBufferEntry(std::shared_ptr<VertexBufferEntry> attributeBufferEntry)
{
	THROW_OBJECT_STATE_ERROR_IF("Can't change geometry of a submitted step which allows instancing", SubmitedStep() && IsInstancingAllowed());

	m_bindableContainer.SetAttributeBufferEntry(std::move(attributeBufferEntry));
}

void RenderGraphicsStep::SetPositionBufferEntry(std::shared_ptr<VertexBufferEntry> positionBufferEntry)
{
	THROW_OBJECT_STATE_ERROR_IF("Can't change geometry of a submitted step which allows instancing", SubmitedStep() && IsInstancingAllowed());

	m_bindableContainer.SetPositionBufferEntry(std::move(positionBufferEntry));
}

void RenderGraphicsStep::SetIndexBufferEntry(std::shared_ptr<IndexBufferEntry> indexBufferEntry)
{
	THROW_OBJECT_STATE_ERROR_IF("Can't change geometry of a submitted step which allows instancing", SubmitedStep() && IsInstancingAllowed());

	m_bindableContainer.SetIndexBufferEntry(std::move(indexBufferEntry));
}

void RenderGraphicsStep::AddBindable(std::shared_ptr<Bindable> bindable)
{
	m_bindableContainer.AddBindable(std::move(bindable));
}

void RenderGraphicsStep::AddBindable(Bindable* bindable)
{
	m_bindableContainer.AddBindable(bindable);
}

const MeshBindableContainer& RenderGraphicsStep::GetBindableContainer() const
{
	return m_bindableContainer;
}

void RenderGraphicsStep::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	m_bindableContainer.Initialize(graphics, pipeline);
}

void RenderGraphicsStep::Update()
{
	m_bindableContainer.Update();
}