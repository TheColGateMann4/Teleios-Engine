#include "ViewPort.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"

#include "Graphics/Core/ResourceList.h"

ViewPort::ViewPort(Graphics& graphics, DirectX::XMFLOAT2 dimensions)
	:
	m_matchWindowWidth(dimensions.x == 0.0f),
	m_matchWindowHeight(dimensions.y == 0.0f)
{
	m_viewport.TopLeftX = 0;
	m_viewport.TopLeftY = 0;
	m_viewport.Width = dimensions.x;
	m_viewport.Height = dimensions.y;
	m_viewport.MinDepth = 0.0f;
	m_viewport.MaxDepth = 1.0f;

	m_viewportRect.left = 0;
	m_viewportRect.top = 0;
	m_viewportRect.right = static_cast<LONG>(dimensions.x);
	m_viewportRect.bottom = static_cast<LONG>(dimensions.y);

	if (m_matchWindowWidth || m_matchWindowHeight)
		UpdateDimensions(graphics);
}

const D3D12_VIEWPORT& ViewPort::GetViewport() const
{
	return m_viewport;
}

const D3D12_RECT& ViewPort::GetViewportRect() const
{
	return m_viewportRect;
}

void ViewPort::BindToCommandList(Graphics& graphics, CommandList* commandList)
{
	if (m_matchWindowWidth || m_matchWindowHeight)
		UpdateDimensions(graphics);

	commandList->SetViewPort(graphics, this);
}

void ViewPort::UpdateDimensions(Graphics& graphics)
{
	if (m_matchWindowWidth)
	{
		const unsigned int width = graphics.GetWidth();
		m_viewport.Width = static_cast<float>(width);
		m_viewportRect.right = static_cast<LONG>(width);
	}

	if (m_matchWindowHeight)
	{
		const unsigned int height = graphics.GetHeight();
		m_viewport.Height = static_cast<float>(height);
		m_viewportRect.bottom = static_cast<LONG>(height);
	}
}

BindableType ViewPort::GetBindableType() const
{
	return BindableType::bindable_viewPort;
}

std::shared_ptr<ViewPort> ViewPort::GetResource(Graphics& graphics, DirectX::XMFLOAT2 dimensions)
{
	return ResourceList::GetResource<ViewPort>(graphics, dimensions);
}

std::string ViewPort::GetIdentifier(DirectX::XMFLOAT2 dimensions)
{
	std::string resultString = "ViewPort#";

	resultString += std::to_string(dimensions.x);
	resultString += std::to_string(dimensions.y);

	return resultString;
}