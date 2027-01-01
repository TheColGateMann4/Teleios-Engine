#include "InputLayout.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Data/DynamicVertex.h"

#include "Graphics/Core/ResourceList.h"

#include <algorithm>

InputLayout::InputLayout(Graphics& graphics, const DynamicVertex::DynamicVertexLayout& layout)
	:
	m_layoutElements(layout.GetInputLayout())
{
	THROW_OBJECT_STATE_ERROR_IF("Input layout cannot exceed 15 elements", layout.GetNumElements() > 15);

	m_desc = {};
	m_desc.pInputElementDescs = m_layoutElements.data();
	m_desc.NumElements = m_layoutElements.size();
}

std::shared_ptr<InputLayout> InputLayout::GetResource(Graphics& graphics, const DynamicVertex::DynamicVertexLayout& layout)
{
	return ResourceList::GetResource<InputLayout>(graphics, layout);
}

std::string InputLayout::GetIdentifier(const DynamicVertex::DynamicVertexLayout& layout)
{
	std::string resultString = "InputLayout#";

	resultString += layout.GetIdentifier();

	return resultString;
}

D3D12_INPUT_LAYOUT_DESC InputLayout::Get()
{
	return m_desc;
}

bool InputLayout::HasSemantic(std::string_view semantic) const
{
	return std::ranges::any_of(m_layoutElements, [semantic](const D3D12_INPUT_ELEMENT_DESC& element) { return semantic == element.SemanticName; });
}

void InputLayout::AddPipelineStateParam(Graphics& graphics, GraphicsPipelineStateParams* params)
{
	params->SetInputLayout(this);
}

BindableType InputLayout::GetBindableType() const
{
	return BindableType::bindable_inputLayout;
}