#pragma once
#include "Ecs/Entity.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/ParticleEffectComponent.h"

#include <cstdint>
#include <span>
#include <vector>

class Registry;

// what the camera sees, for culling and the level of detail
struct ParticleView
{
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	Frustum frustum = {};
};

// simulates the particle effects of a scene. Needs no GPU
class ParticleSystem
{
public:
	// looping emitters which were out of view for this long are paused
	static constexpr float offscreenPauseDelay = 1.0f;

public:
	// needs updated world transforms. Entities with destroyWhenFinished which are done are appended to 'finished'
	void Update(Registry& registry, float deltaTime, const ParticleView& view, std::vector<Entity>& finished);

	// the entity of the component is going away. Its particles live on, without new ones
	void Detach(ParticleEffectComponent& effect);

	// of the whole scene, far effects shrink first
	void SetMaxParticles(std::uint32_t maxParticles);

public: // as of the last Update
	// emitters with particles in view
	std::span<const ParticleEmitter* const> GetVisibleEmitters() const;
	std::uint32_t GetParticleCount() const;
	std::uint32_t GetEmitterCount() const;
	// emitters of destroyed entities which still have particles
	std::size_t GetDetachedCount() const;

private:
	struct Work
	{
		ParticleEmitterInstance* instance;
		float distance;
		std::uint32_t demand; // particles it would have without the limit of the scene
		float lodFactor;
	};

private:
	void UpdateEffect(ParticleEffectComponent& effect, const DirectX::XMMATRIX& worldTransform);
	void AddWork(ParticleEmitterInstance& instance, float deltaTime, const ParticleView& view);
	void ApplyLimit();

private:
	std::vector<ParticleEmitterInstance> m_detached;
	std::vector<Work> m_work; // kept to reuse the memory
	std::vector<const ParticleEmitter*> m_visible;

	std::uint32_t m_maxParticles = SceneLimits::maxParticles;
	std::uint32_t m_particleCount = 0;
	std::uint32_t m_emitterCount = 0;
};
