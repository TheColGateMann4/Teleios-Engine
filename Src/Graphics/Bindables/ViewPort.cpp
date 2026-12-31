#include "ViewPort.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"

#include "Graphics/Core/ResourceList.h"

ViewPort::ViewPort(Graphics& graphics, DirectX::XMFLOAT2 dimensions)
	:
	m_requestedDimensions(dimensions)
{
	m_viewport.TopLeftX = 0;
	m_viewport.TopLeftY = 0;
	m_viewport.MinDepth = 0.0f;
	m_viewport.MaxDepth = 1.0f;

	SetDimensions(
		dimensions.x == 0.0f ? graphics.GetWidth() : dimensions.x,
		dimensions.y == 0.0f ? graphics.GetHeight() : dimensions.y
	);
}

void ViewPort::SetDimensions(float width, float height)
{
	m_viewport.Width = width;
	m_viewport.Height = height;

	m_viewportRect.left = m_viewportRect.top = 0;
	m_viewportRect.bottom = height;
	m_viewportRect.right = width;
}

void ViewPort::SetRequestedDimensions(DirectX::XMFLOAT2 dimensions)
{
	m_requestedDimensions = dimensions;

	SetDimensions(dimensions.x, dimensions.y);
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
	// the window can change its size, only between frames
	if (m_requestedDimensions.x == 0.0f)
		SetDimensions(graphics.GetWidth(), m_viewport.Height);
	if (m_requestedDimensions.y == 0.0f)
		SetDimensions(m_viewport.Width, graphics.GetHeight());

	commandList->SetViewPort(graphics, this);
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