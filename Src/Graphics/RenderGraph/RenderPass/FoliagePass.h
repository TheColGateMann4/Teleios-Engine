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
	// what the draws of one pass bind
	struct DrawState
	{
		BindableContainer bindables;
		std::shared_ptr<RootSignature> rootSignature;
		std::shared_ptr<GraphicsPipelineState> pipelineState;
		RootSignatureLayout layout;
	};

public:
	FoliagePass(Graphics& graphics);
	virtual ~FoliagePass() = default;

	// builds the root signature and pipeline state from the bindables
	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// uploads new fields and chooses the visible cells. Records copies, so it has to be outside of render passes
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

public: // for FoliageVelocityPass, which draws the same again
	// what the shaders read and the fixed state, without shaders and depth state
	void AddSharedBindables(Graphics& graphics, BindableContainer& bindables) const;

	// root signature and pipeline state from the bindables of 'state', for the targets of 'pass'
	static void BuildState(Graphics& graphics, const RenderPass& pass, DrawState& state);

	// draws of the last Prepare into the targets of 'pass', 'onlyWind' leaves out the fields which stand still
	void DrawFields(Graphics& graphics, CommandList* commandList, RenderPass& pass, DrawState& state, bool onlyWind);

	// whether the last Prepare left anything which the wind moves
	bool HasWindDraws() const;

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
	DrawState m_state;

	std::shared_ptr<ParticleBuffer> m_instanceBuffer; // a structured buffer in space 2, as those of particles
	std::shared_ptr<ParticleBuffer> m_vertexBuffer;
	std::shared_ptr<RootSignatureConstants> m_constants;

	std::vector<Uploaded> m_uploaded;
	std::vector<Field> m_fields;
	std::vector<Foliage::Draw> m_draws;
	DirectX::XMFLOAT3 m_cameraPosition = {};
	unsigned int m_cameraIndex = 0;
	std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now(); // of the wind
	float m_time = 0.0f; // of the wind, read once per frame for all draws
	float m_previousTime = 0.0f; // of the last frame
};
