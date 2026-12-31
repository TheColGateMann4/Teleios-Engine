#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Particles/ParticleSorting.h"
#include "ParticleAssets.h"

class Graphics;
class Pipeline;
class Scene;
class CommandList;
class ParticleBuffer;

// turns the visible emitters of a frame into the buffers which the particle passes draw from
class ParticleRenderData
{
public:
	struct MeshDraw
	{
		unsigned int firstInstance;
		unsigned int instanceCount;
		ParticleAssets::MeshRange mesh;
	};

public:
	ParticleRenderData(Graphics& graphics);
	~ParticleRenderData();

public:
	void Initialize(Graphics& graphics, Pipeline& pipeline);

	// records copies, so it has to be outside of render passes
	void Prepare(Graphics& graphics, Pipeline& pipeline, Scene& scene);

	// billboards and trail segments, one quad each
	unsigned int GetQuadCount() const;
	const std::vector<MeshDraw>& GetMeshDraws() const;

public: // buffers, at the registers of Particle.hlsli
	std::shared_ptr<ParticleBuffer> GetInstanceBuffer() const;		// t0, billboards
	std::shared_ptr<ParticleBuffer> GetEmitterBuffer() const;		// t1
	std::shared_ptr<ParticleBuffer> GetFrameBuffer() const;			// t2
	std::shared_ptr<ParticleBuffer> GetOrderBuffer() const;			// t3 of the quads
	std::shared_ptr<ParticleBuffer> GetTrailBuffer() const;			// t4 of the quads
	std::shared_ptr<ParticleBuffer> GetMeshInstanceBuffer() const;	// t0 of the meshes
	std::shared_ptr<ParticleBuffer> GetMeshVertexBuffer() const;	// t3 of the meshes

private:
	void PrepareTrails(const std::vector<std::uint32_t>& trailEmitters, std::span<const ParticleEmitter* const> emitters, const DirectX::XMFLOAT3& cameraPosition);

private:
	ParticleAssets m_assets;
	ParticleSorting m_sorting;

	std::shared_ptr<ParticleBuffer> m_instanceBuffer;
	std::shared_ptr<ParticleBuffer> m_emitterBuffer;
	std::shared_ptr<ParticleBuffer> m_frameBuffer;
	std::shared_ptr<ParticleBuffer> m_orderBuffer;
	std::shared_ptr<ParticleBuffer> m_trailBuffer;
	std::shared_ptr<ParticleBuffer> m_meshInstanceBuffer;
	std::shared_ptr<ParticleBuffer> m_meshVertexBuffer;

	unsigned int m_quadCount = 0;
	std::vector<MeshDraw> m_meshDraws;
	size_t m_uploadedMeshVertices = 0;

	// kept to reuse the memory
	std::vector<std::uint32_t> m_trailEmitters;
	std::vector<std::uint32_t> m_meshEmitters;
	std::vector<std::uint32_t> m_segments; // first point of each
	std::vector<std::byte> m_points;
};
