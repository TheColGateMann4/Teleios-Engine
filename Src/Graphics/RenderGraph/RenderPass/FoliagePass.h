#pragma once
#include "RenderPass.h"
#include "Graphics/Core/BindableContainer.h"
#include "Graphics/Core/RootSignatureLayout.h"
#include "Scene/Foliage.h"

#include <chrono>

class ParticleBuffer;
class RootSignature;
class GraphicsPipelineState;
class RootSignatureConstants;

// draws the FoliageComponents into the G-buffer, after the meshes, with a depth test of its own
class FoliagePass : public RenderPass
{
public:
	FoliagePass(Graphics& graphics);
	virtual ~FoliagePass() = default;

	// builds the root signature and pipeline state from the bindables
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// uploads new fields and chooses the visible cells. Records copies, so it has to be outside of render passes
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// of one field in the buffers, which hold all of them one after another
	struct Uploaded
	{
		std::shared_ptr<const FoliageField> field; // kept, so that its address isn't reused
		std::uint32_t firstInstance = 0;
		std::vector<std::uint32_t> firstVertices; // of each kind
	};

	// of one field in this frame
	struct Field
	{
		FoliageSettings settings;
		size_t uploaded = 0;
		size_t firstDraw = 0;
		size_t drawCount = 0;
	};

	void Upload(Graphics& graphics, CommandList* commandList, const std::vector<std::shared_ptr<const FoliageField>>& fields);

private:
	BindableContainer m_bindableContainer;
	std::shared_ptr<RootSignature> m_rootSignature;
	std::shared_ptr<GraphicsPipelineState> m_pipelineState;
	RootSignatureLayout m_rootSignatureLayout;

	std::shared_ptr<ParticleBuffer> m_instanceBuffer; // a structured buffer in space 2, as those of particles
	std::shared_ptr<ParticleBuffer> m_vertexBuffer;
	std::shared_ptr<RootSignatureConstants> m_constants;

	std::vector<Uploaded> m_uploaded;
	std::vector<Field> m_fields;
	std::vector<Foliage::Draw> m_draws;
	DirectX::XMFLOAT3 m_cameraPosition = {};
	unsigned int m_cameraIndex = 0;
	std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now(); // of the wind
};
