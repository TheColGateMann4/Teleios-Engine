#pragma once
#include "RenderPass.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Core/RootSignatureLayout.h"
#include "Scene/Decals.h"

class ParticleBuffer;
class RootSignature;
class GraphicsPipelineState;
class RootSignatureConstants;
class GraphicsTexture;
class Texture;
class ShaderResourceViewMultiResource;
class Pipeline;
struct DecalComponent;

// paints the DecalComponents into rt0 and rt2 of the G-buffer, from the depth of the meshes. Runs before the foliage,
// which gets none this way. Its two render targets have to be added in that order
class DecalPass : public RenderPass
{
public:
	DecalPass(Graphics& graphics, std::shared_ptr<ShaderResourceViewMultiResource> depth);
	virtual ~DecalPass() = default;

	// builds the root signature and pipeline states from the bindables
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// uploads new images and the visible decals. Records copies, so it has to be outside of render passes
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

	// also makes the depth readable, only with something to paint
	virtual void SetCorrectStates(Graphics& graphics, CommandList* commandList) override;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// has to match VS_Decal.hlsl and PS_Decal.hlsl
	struct Instance
	{
		DirectX::XMFLOAT4X4 boxToView;
		DirectX::XMFLOAT4X4 viewToBox;
		DirectX::XMFLOAT4 color; // alpha: opacity
		std::uint32_t albedoIndex;
		std::uint32_t normalIndex; // noTexture without a normal map
		float cosFadeStart;
		float cosFadeEnd;
		float normalStrength;
		float winding; // -1 for mirrored boxes
		DirectX::XMFLOAT2 padding;
	};

	// decals which follow each other in painting order and share a draw
	struct Run
	{
		std::optional<float> roughness;
		std::uint32_t firstInstance = 0;
		std::uint32_t instanceCount = 0;
	};

	struct GeneratedTexture
	{
		std::shared_ptr<const DecalImage> image; // kept, so that its address isn't reused
		std::shared_ptr<GraphicsTexture> texture;
		unsigned int descriptor = 0;
	};

	struct LoadedTexture
	{
		std::shared_ptr<Texture> texture;
		unsigned int descriptor = 0;
	};

	// index into the bindless textures, uploaded on first use
	unsigned int GetTexture(Graphics& graphics, const std::shared_ptr<const DecalImage>& image, bool isColor);
	unsigned int GetTexture(Graphics& graphics, const std::string& path, bool isColor);

private:
	std::shared_ptr<ShaderResourceViewMultiResource> m_depth;
	BindableContainer m_bindableContainer;
	std::shared_ptr<RootSignature> m_rootSignature;
	std::array<std::shared_ptr<GraphicsPipelineState>, 2> m_pipelineStates; // keeping and writing the roughness
	RootSignatureLayout m_rootSignatureLayout;

	std::shared_ptr<ParticleBuffer> m_instanceBuffer; // a structured buffer in space 2, as those of particles
	std::shared_ptr<RootSignatureConstants> m_constants;

	std::unordered_map<const DecalImage*, GeneratedTexture> m_generatedTextures;
	std::unordered_map<std::string, LoadedTexture> m_loadedTextures;
	std::shared_ptr<const DecalImage> m_white;

	std::vector<Run> m_runs;
	DirectX::XMFLOAT4 m_projection = {}; // _11, _22, _33, _43
	DirectX::XMFLOAT2 m_jitterOffset = {}; // _31, _32
	float m_mipBias = 0.0f;
};
