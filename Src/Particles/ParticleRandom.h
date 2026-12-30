#pragma once
#include <cstdint>

// small generator (PCG), the same seed gives the same sequence on every machine
class ParticleRandom
{
public:
	ParticleRandom() = default;
	explicit ParticleRandom(std::uint32_t seed)
		:
		m_state(seed)
	{
		Next();
	}

	std::uint32_t Next()
	{
		const std::uint32_t old = m_state;
		m_state = old * 747796405u + 2891336453u;

		const std::uint32_t word = ((old >> ((old >> 28u) + 4u)) ^ old) * 277803737u;
		return (word >> 22u) ^ word;
	}

	// 0 to 1, without 1
	float Unit()
	{
		return static_cast<float>(Next() >> 8u) * (1.0f / 16777216.0f);
	}

	float Range(float min, float max)
	{
		return min + (max - min) * Unit();
	}

private:
	std::uint32_t m_state = 0;
};
