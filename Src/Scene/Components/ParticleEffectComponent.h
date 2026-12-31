#pragma once
#include "Particles/ParticleEmitter.h"

#include <DirectXMath.h>

#include <cstdint>
#include <memory>
#include <vector>

// one running emitter, runtime data of ParticleSystem
struct ParticleEmitterInstance
{
	std::unique_ptr<ParticleEmitter> emitter;
	DirectX::XMFLOAT4X4 transform = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }; // of the emitter in the world
	float offscreenTime = 0.0f;
	bool isUpdated = false;	// its bounds are known
	bool isPaused = false;
};

// emitters which follow the entity. A headless scene keeps the component, and nothing happens
struct ParticleEffectComponent
{
	ParticleEffectDescription description; // call MarkChanged after changing it
	bool playing = true;
	bool destroyWhenFinished = false;

	// runtime data
	std::vector<ParticleEmitterInstance> emitters;
	std::uint32_t revision = 0;
	std::uint32_t appliedRevision = 0;
	bool appliedPlaying = false;
	bool wasStarted = false;
	bool isRestartRequested = false;
	bool isTeleportRequested = false;

	// the emitters can only be moved
	ParticleEffectComponent() = default;
	ParticleEffectComponent(ParticleEffectComponent&&) noexcept = default;
	ParticleEffectComponent& operator=(ParticleEffectComponent&&) noexcept = default;

	void MarkChanged()
	{
		revision++;
	}

	// removes all particles and plays from the beginning
	void Restart()
	{
		isRestartRequested = true;
		playing = true;
	}

	// after a jump of the entity, so that no particles are spread over the way
	void Teleport()
	{
		isTeleportRequested = true;
	}

	std::uint32_t GetParticleCount() const
	{
		std::uint32_t count = 0;

		for (const ParticleEmitterInstance& instance : emitters)
			count += instance.emitter->GetCount();

		return count;
	}
};
