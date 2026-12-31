#include "ViewPort.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/Core/CommandList.h"

#include "Graphics/Core/ResourceList.h"

ViewPort::ViewPort(Graphics& graphics, DirectX::XMFLOAT2 dimensions, TargetSize followedSize)
	:
	m_requestedDimensions(dimensions),
	m_followedSize(followedSize)
{
	m_viewport.TopLeftX = 0;
	m_viewport.TopLeftY = 0;
	m_viewport.MinDepth = 0.0f;
	m_viewport.MaxDepth = 1.0f;

	const DirectX::XMUINT2 followed = graphics.GetSize(followedSize);

	SetDimensions(
		dimensions.x == 0.0f ? followed.x : dimensions.x,
		dimensions.y == 0.0f ? followed.y : dimensions.y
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

void ViewPort::SetDepthRange(float minDepth, float maxDepth)
{
	m_viewport.MinDepth = minDepth;
	m_viewport.MaxDepth = maxDepth;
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
	// the followed size can change, only between frames
	if (m_requestedDimensions.x == 0.0f)
		SetDimensions(graphics.GetSize(m_followedSize).x, m_viewport.Height);
	if (m_requestedDimensions.y == 0.0f)
		SetDimensions(m_viewport.Width, graphics.GetSize(m_followedSize).y);

	commandList->SetViewPort(graphics, this);
}

BindableType ViewPort::GetBindableType() const
{
	return BindableType::bindable_viewPort;
}

std::shared_ptr<ViewPort> ViewPort::GetResource(Graphics& graphics, DirectX::XMFLOAT2 dimensions, TargetSize followedSize)
{
	return ResourceList::GetResource<ViewPort>(graphics, dimensions, followedSize);
}

std::string ViewPort::GetIdentifier(DirectX::XMFLOAT2 dimensions, TargetSize followedSize)
{
	std::string resultString = "ViewPort#";

	resultString += std::to_string(dimensions.x);
	resultString += std::to_string(dimensions.y);
	resultString += followedSize == TargetSize::Output ? "#Output" : "#Render";

	return resultString;
}