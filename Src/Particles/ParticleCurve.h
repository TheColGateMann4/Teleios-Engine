#pragma once
#include <DirectXMath.h>

#include <array>
#include <cstdint>

constexpr std::uint32_t particleCurveMaxKeys = 8;
constexpr std::uint32_t particleCurveSampleCount = 64;

template<class T>
class TypeBuilder;

// values over the life of a particle, time goes from 0 to 1
class ParticleCurve
{
public:
	struct Key
	{
		float time = 0.0f;
		float value = 0.0f;
	};

	using Samples = std::array<float, particleCurveSampleCount>;

public:
	// keys are kept in order of time. Throws over particleCurveMaxKeys
	ParticleCurve& Add(float time, float value);

	// 1 without keys, straight lines between them
	float Evaluate(float time) const;
	Samples Bake() const;

	std::uint32_t GetKeyCount() const;
	const Key& GetKey(std::uint32_t index) const;

private:
	friend void Describe(TypeBuilder<ParticleCurve>& type); // for saving, see ComponentDescriptions.h

	std::array<Key, particleCurveMaxKeys> m_keys = {};
	std::uint32_t m_count = 0;
};

class ParticleGradient
{
public:
	struct Key
	{
		float time = 0.0f;
		DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
	};

	// one table for each channel
	using Samples = std::array<std::array<float, particleCurveSampleCount>, 4>;

public:
	ParticleGradient& Add(float time, DirectX::XMFLOAT4 color);

	// white without keys
	DirectX::XMFLOAT4 Evaluate(float time) const;
	Samples Bake() const;

	std::uint32_t GetKeyCount() const;
	const Key& GetKey(std::uint32_t index) const;

private:
	friend void Describe(TypeBuilder<ParticleGradient>& type);

	std::array<Key, particleCurveMaxKeys> m_keys = {};
	std::uint32_t m_count = 0;
};
