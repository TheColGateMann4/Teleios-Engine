#pragma once
#include "ParticleEmitter.h"

#include <DirectXMath.h>

#include <cstdint>
#include <span>

// what a billboard is drawn from, in world space. Matches a structured buffer of 48 bytes
struct ParticleInstance
{
	DirectX::XMFLOAT3 position;
	float size;
	DirectX::XMFLOAT3 velocity;		// movement, for stretching
	float rotation;
	std::uint32_t color;			// R8G8B8A8, red in the low byte, not multiplied by the intensity
	float frame;
	float normalizedAge;
	std::uint32_t emitterIndex;		// in the span of emitters
};

static_assert(sizeof(ParticleInstance) == 48);

// billboards and stretched billboards share one draw, trails and meshes are drawn apart
bool IsParticleBillboard(const ParticleEmitter& emitter);

std::uint32_t CountParticleInstances(std::span<const ParticleEmitter* const> emitters);

// particles of the billboard emitters, one emitter after another. Only writes to 'instances', so it may be upload memory
// returns how many were written, throws if they don't fit
std::uint32_t WriteParticleInstances(std::span<const ParticleEmitter* const> emitters, std::span<ParticleInstance> instances);

// all particles of one emitter of any mode, such as a mesh emitter. 'instances' has to have room for them
void WriteParticleEmitterInstances(const ParticleEmitter& emitter, std::uint32_t emitterIndex, std::span<ParticleInstance> instances);
