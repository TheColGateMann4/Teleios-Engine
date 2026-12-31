#pragma once
#include "RenderPass.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Core/RootSignatureLayout.h"

#include <chrono>

class ParticleBuffer;
class RootSignature;
class GraphicsPipelineState;
class RootSignatureConstants;
class ScaledRenderTarget;
class ShaderResourceView;
class ShaderResourceViewMultiResource;

// draws the WaterComponents over the opaque picture and the sky, before the transparent surfaces and particles.
// It reads a copy of the picture and the depth, then writes its own depth: what is transparent and under water is hidden
class WaterPass : public RenderPass
{
public:
	// the scene target and the views of the depth (t3). The depth of the pass is set by the graph
	WaterPass(Graphics& graphics, std::shared_ptr<RenderTarget> sceneTarget, std::shared_ptr<ShaderResourceViewMultiResource> depth);
	virtual ~WaterPass() = default;

	// builds the root signature and pipeline states from the bindables, the shadow maps have to be added before
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	void AddBindable(std::shared_ptr<Bindable> bindable);

	// chooses and uploads the visible surfaces. Records copies, so it has to be outside of render passes
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

	virtual void OnResize(Graphics& graphics) override;

	// the states change between the draws
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// has to match Water.hlsli
	struct Instance
	{
		DirectX::XMFLOAT3 center;
		float clarity;
		DirectX::XMFLOAT2 axisX;
		DirectX::XMFLOAT2 halfSize;
		DirectX::XMFLOAT3 color;
		float roughness;
		float waveSize;
		float waveStrength;
		float waveSpeed;
		float padding;
	};

	// what one of the two draws binds
	struct DrawState
	{
		std::shared_ptr<RootSignature> rootSignature;
		std::shared_ptr<GraphicsPipelineState> pipelineState;
		RootSignatureLayout layout;
	};

	void Bind(Graphics& graphics, CommandList* commandList, const DrawState& state);

private:
	std::shared_ptr<RenderTarget> m_sceneTarget;
	std::shared_ptr<ShaderResourceViewMultiResource> m_depth;
	std::shared_ptr<ScaledRenderTarget> m_sceneCopy; // 1x1 while the scene has no water
	std::shared_ptr<ShaderResourceView> m_sceneCopyView;

	BindableContainer m_bindableContainer;
	// the depth draw has a root signature without the textures, since the depth becomes a target while they are bound
	DrawState m_colorState;
	DrawState m_depthState;

	std::shared_ptr<ParticleBuffer> m_instanceBuffer; // a structured buffer in space 2, as those of particles
	std::shared_ptr<RootSignatureConstants> m_constants;

	unsigned int m_surfaceCount = 0;
	unsigned int m_cameraIndex = 0;
	DirectX::XMFLOAT4 m_projection = {}; // _11, _22, _33, _43
	DirectX::XMFLOAT2 m_jitterOffset = {}; // _31, _32
	bool m_allocated = false;
	std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now(); // of the waves
};
