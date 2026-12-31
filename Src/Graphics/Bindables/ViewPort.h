#pragma once
#include "Bindable.h"
#include "Graphics/TargetSize.h"

class Graphics;
class Pipeline;

class ViewPort : public Bindable, public CommandListBindable
{
public:
	// without dimensions the view port follows 'followedSize'
	ViewPort(Graphics& graphics, DirectX::XMFLOAT2 dimensions = {}, TargetSize followedSize = TargetSize::Render);

public:
	const D3D12_VIEWPORT& GetViewport() const;
	const D3D12_RECT& GetViewportRect() const;

	virtual void BindToCommandList(Graphics& graphics, CommandList* commandList) override;

	virtual BindableType GetBindableType() const override;

	// only for view ports which are not shared through ResourceList
	void SetRequestedDimensions(DirectX::XMFLOAT2 dimensions);
	void SetDepthRange(float minDepth, float maxDepth);

public:
	static std::shared_ptr<ViewPort> GetResource(Graphics& graphics, DirectX::XMFLOAT2 dimensions = {}, TargetSize followedSize = TargetSize::Render);

	static std::string GetIdentifier(DirectX::XMFLOAT2 dimensions, TargetSize followedSize);

private:
	void SetDimensions(float width, float height);

private:
	D3D12_VIEWPORT m_viewport = {};
	D3D12_RECT m_viewportRect = {};
	DirectX::XMFLOAT2 m_requestedDimensions; // zero follows m_followedSize
	TargetSize m_followedSize;
};