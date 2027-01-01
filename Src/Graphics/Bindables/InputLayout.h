#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Bindable.h"

class Graphics;
class GraphicsPipelineState;

namespace DynamicVertex
{
	class DynamicVertexLayout;
};

class InputLayout : public Bindable, public PipelineStateBindable
{
public:
	InputLayout(Graphics& graphics, const DynamicVertex::DynamicVertexLayout& layout);

public:
	static std::shared_ptr<InputLayout> GetResource(Graphics& graphics, const DynamicVertex::DynamicVertexLayout& layout);

	static std::string GetIdentifier(const DynamicVertex::DynamicVertexLayout& layout);

public:
	D3D12_INPUT_LAYOUT_DESC Get();

	// such as "COLOR"
	bool HasSemantic(std::string_view semantic) const;

	virtual void AddPipelineStateParam(Graphics& graphics, GraphicsPipelineStateParams* params) override;

	virtual BindableType GetBindableType() const override;

private:
	std::vector<D3D12_INPUT_ELEMENT_DESC> m_layoutElements;
	D3D12_INPUT_LAYOUT_DESC m_desc;
};

