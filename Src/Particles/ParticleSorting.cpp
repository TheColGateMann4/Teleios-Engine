#include "ParticleSorting.h"
#include "ParticleSimulation.h"

#include <array>
#include <cfloat>

namespace
{
	// stable counting sort by one byte of the key
	template<class GetIndex>
	void SortByByte(const std::uint16_t* keys, std::uint32_t* output, std::uint32_t count, int shift, GetIndex getIndex)
	{
		std::array<std::uint32_t, 256> positions = {};

		for (std::uint32_t i = 0; i < count; i++)
			positions[static_cast<std::size_t>((keys[i] >> shift) & 0xFF)]++;

		std::uint32_t total = 0;

		for (std::uint32_t& position : positions)
		{
			const std::uint32_t amount = position;
			position = total;
			total += amount;
		}

		for (std::uint32_t i = 0; i < count; i++)
		{
			const std::uint32_t index = getIndex(i);
			output[positions[static_cast<std::size_t>((keys[index] >> shift) & 0xFF)]++] = index;
		}
	}
}

std::span<const std::uint32_t> ParticleSorting::Sort(std::span<const ParticleEmitter* const> emitters, const DirectX::XMFLOAT3& cameraPosition,
	const DirectX::XMFLOAT3& cameraForward)
{
	const std::uint32_t count = CountParticleInstances(emitters);

	m_depths.resize(count);
	m_keys.resize(count);
	m_temporary.resize(count);
	m_order.resize(count);

	bool needsOrder = false;

	for (const ParticleEmitter* emitter : emitters)
		if (IsParticleBillboard(*emitter) && emitter->GetCount() != 0 && emitter->GetDescription().render.blend == ParticleBlendMode::Alpha)
			needsOrder = true;

	if (!needsOrder)
	{
		for (std::uint32_t i = 0; i < count; i++)
			m_order[i] = i;

		return m_order;
	}

	// depth of every particle along the view direction
	float* __restrict depths = m_depths.data();

	for (const ParticleEmitter* emitter : emitters)
	{
		if (!IsParticleBillboard(*emitter))
			continue;

		DirectX::XMFLOAT4X4 m;
		DirectX::XMStoreFloat4x4(&m, emitter->GetSimulationTransform());

		// depth = dot(position * matrix - camera, forward)
		const float scaleX = m._11 * cameraForward.x + m._12 * cameraForward.y + m._13 * cameraForward.z;
		const float scaleY = m._21 * cameraForward.x + m._22 * cameraForward.y + m._23 * cameraForward.z;
		const float scaleZ = m._31 * cameraForward.x + m._32 * cameraForward.y + m._33 * cameraForward.z;
		const float offset = (m._41 - cameraPosition.x) * cameraForward.x + (m._42 - cameraPosition.y) * cameraForward.y +
			(m._43 - cameraPosition.z) * cameraForward.z;

		const float* __restrict const x = emitter->Get(ParticleAttribute::PositionX).data();
		const float* __restrict const y = emitter->Get(ParticleAttribute::PositionY).data();
		const float* __restrict const z = emitter->Get(ParticleAttribute::PositionZ).data();
		const std::uint32_t amount = emitter->GetCount();

		for (std::uint32_t i = 0; i < amount; i++)
			depths[i] = x[i] * scaleX + y[i] * scaleY + z[i] * scaleZ + offset;

		depths += amount;
	}

	float nearest = FLT_MAX;
	float farthest = -FLT_MAX;
	ParticleSimulation::Extend(nearest, farthest, m_depths.data(), count);

	// the farthest particle gets the smallest key
	const float scale = farthest > nearest ? 65535.0f / (farthest - nearest) : 0.0f;

	for (std::uint32_t i = 0; i < count; i++)
		m_keys[i] = static_cast<std::uint16_t>(static_cast<int>((farthest - m_depths[i]) * scale));

	SortByByte(m_keys.data(), m_temporary.data(), count, 0, [](std::uint32_t i) { return i; });
	SortByByte(m_keys.data(), m_order.data(), count, 8, [this](std::uint32_t i) { return m_temporary[i]; });

	return m_order;
}

void ParticleSorting::Reserve(std::size_t count)
{
	m_depths.reserve(count);
	m_keys.reserve(count);
	m_temporary.reserve(count);
	m_order.reserve(count);
}

std::size_t ParticleSorting::GetMemorySize() const
{
	return m_depths.capacity() * sizeof(float) + m_keys.capacity() * sizeof(std::uint16_t) +
		(m_temporary.capacity() + m_order.capacity()) * sizeof(std::uint32_t);
}
