#pragma once
#include "ParticleInstances.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// one back to front order for the billboards of all visible emitters, so that they can be drawn with one call
class ParticleSorting
{
public:
	// indices into what WriteParticleInstances writes for the same emitters. Valid until the next call
	// additive particles are sorted as well, since alpha blended ones may be between them. Without any alpha blended emitter nothing is sorted
	std::span<const std::uint32_t> Sort(std::span<const ParticleEmitter* const> emitters, const DirectX::XMFLOAT3& cameraPosition, const DirectX::XMFLOAT3& cameraForward);

	// memory is kept between calls and only grows
	void Reserve(std::size_t count);
	std::size_t GetMemorySize() const;

private:
	std::vector<float> m_depths;
	std::vector<std::uint16_t> m_keys;
	std::vector<std::uint32_t> m_temporary;
	std::vector<std::uint32_t> m_order;
};
