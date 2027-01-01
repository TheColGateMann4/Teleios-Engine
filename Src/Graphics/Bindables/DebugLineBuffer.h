#pragma once
#include "Includes/CppIncludes.h"

#include "Bindable.h"
#include "Graphics/Resources/GraphicsBuffer.h"

#include <span>

class Graphics;
struct DebugVertex;

// vertices of the debug lines as a root SRV (t0), read by the GPU from an upload buffer for each frame in flight
class DebugLineBuffer : public Bindable, public RootSignatureBindable
{
public:
	DebugLineBuffer(Graphics& graphics);

public:
	virtual void AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams) override;

	virtual void BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding) override;

	virtual BindableType GetBindableType() const override;

	virtual RootSignatureBindableType GetRootSignatureBindableType() const override;

	virtual D3D12_GPU_VIRTUAL_ADDRESS GetGPUAddress(Graphics& graphics) const override;

public:
	// writes both lists one after the other into the buffer of the current frame, which grows if needed
	void Upload(Graphics& graphics, std::span<const DebugVertex> first, std::span<const DebugVertex> second);

private:
	std::vector<std::unique_ptr<GraphicsBuffer>> m_buffers; // one for each frame in flight, made when first needed
	unsigned int m_currentIndex = 0;
};
