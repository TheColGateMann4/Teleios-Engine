#pragma once
#include "ParticleDescription.h"
#include "ParticleRandom.h"

struct ParticleSpawnPoint
{
	DirectX::XMFLOAT3 position;
	DirectX::XMFLOAT3 direction;	// length 1
};

// a random point of the shape, in the space of the emitter
ParticleSpawnPoint SampleParticleShape(const ParticleShape& shape, ParticleRandom& random);
