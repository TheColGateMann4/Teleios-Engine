#include "ParticleCurve.h"

#include "Macros/ErrorMacros.h"

namespace
{
	// index of the first key after 'time', the keys before it are not later
	template<class Key>
	std::uint32_t FindNext(const std::array<Key, particleCurveMaxKeys>& keys, std::uint32_t count, float time)
	{
		std::uint32_t next = 0;

		while (next < count && keys[next].time <= time)
			next++;

		return next;
	}

	template<class Key>
	void Insert(std::array<Key, particleCurveMaxKeys>& keys, std::uint32_t& count, const Key& key)
	{
		THROW_INTERNAL_ERROR_IF("Too many keys in particle curve", count >= particleCurveMaxKeys);

		const std::uint32_t position = FindNext(keys, count, key.time);

		for (std::uint32_t i = count; i > position; i--)
			keys[i] = keys[i - 1];

		keys[position] = key;
		count++;
	}

	float Interpolate(float first, float second, float factor)
	{
		return first + (second - first) * factor;
	}

	float GetSampleTime(std::uint32_t index)
	{
		return static_cast<float>(index) / static_cast<float>(particleCurveSampleCount - 1);
	}
}

ParticleCurve& ParticleCurve::Add(float time, float value)
{
	Insert(m_keys, m_count, Key{ time, value });
	return *this;
}

float ParticleCurve::Evaluate(float time) const
{
	if (m_count == 0)
		return 1.0f;

	const std::uint32_t next = FindNext(m_keys, m_count, time);

	if (next == 0)
		return m_keys[0].value;
	if (next == m_count)
		return m_keys[m_count - 1].value;

	const Key& first = m_keys[next - 1];
	const Key& second = m_keys[next];

	return Interpolate(first.value, second.value, (time - first.time) / (second.time - first.time));
}

ParticleCurve::Samples ParticleCurve::Bake() const
{
	Samples samples;

	for (std::uint32_t i = 0; i < particleCurveSampleCount; i++)
		samples[i] = Evaluate(GetSampleTime(i));

	return samples;
}

const ParticleCurve::Key& ParticleCurve::GetKey(std::uint32_t index) const
{
	THROW_INTERNAL_ERROR_IF("Particle curve has no key at this index", index >= m_count);

	return m_keys[index];
}

std::uint32_t ParticleGradient::GetKeyCount() const
{
	return m_count;
}

const ParticleGradient::Key& ParticleGradient::GetKey(std::uint32_t index) const
{
	THROW_INTERNAL_ERROR_IF("Particle gradient has no key at this index", index >= m_count);

	return m_keys[index];
}

std::uint32_t ParticleCurve::GetKeyCount() const
{
	return m_count;
}

ParticleGradient& ParticleGradient::Add(float time, DirectX::XMFLOAT4 color)
{
	Insert(m_keys, m_count, Key{ time, color });
	return *this;
}

DirectX::XMFLOAT4 ParticleGradient::Evaluate(float time) const
{
	if (m_count == 0)
		return { 1.0f, 1.0f, 1.0f, 1.0f };

	const std::uint32_t next = FindNext(m_keys, m_count, time);

	if (next == 0)
		return m_keys[0].color;
	if (next == m_count)
		return m_keys[m_count - 1].color;

	const Key& first = m_keys[next - 1];
	const Key& second = m_keys[next];
	const float factor = (time - first.time) / (second.time - first.time);

	return {
		Interpolate(first.color.x, second.color.x, factor),
		Interpolate(first.color.y, second.color.y, factor),
		Interpolate(first.color.z, second.color.z, factor),
		Interpolate(first.color.w, second.color.w, factor) };
}

ParticleGradient::Samples ParticleGradient::Bake() const
{
	Samples samples;

	for (std::uint32_t i = 0; i < particleCurveSampleCount; i++)
	{
		const DirectX::XMFLOAT4 color = Evaluate(GetSampleTime(i));

		samples[0][i] = color.x;
		samples[1][i] = color.y;
		samples[2][i] = color.z;
		samples[3][i] = color.w;
	}

	return samples;
}
