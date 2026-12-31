#include "ParticleInstances.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	inline std::uint32_t ToByte(float value)
	{
		value = value > 0.0f ? value : 0.0f;
		value = value < 1.0f ? value : 1.0f;

		return static_cast<std::uint32_t>(static_cast<int>(value * 255.0f + 0.5f));
	}
}

bool IsParticleBillboard(const ParticleEmitter& emitter)
{
	const ParticleRenderMode mode = emitter.GetDescription().render.mode;

	return mode == ParticleRenderMode::Billboard || mode == ParticleRenderMode::StretchedBillboard;
}

std::uint32_t CountParticleInstances(std::span<const ParticleEmitter* const> emitters)
{
	std::uint32_t count = 0;

	for (const ParticleEmitter* emitter : emitters)
		if (IsParticleBillboard(*emitter))
			count += emitter->GetCount();

	return count;
}

std::uint32_t WriteParticleInstances(std::span<const ParticleEmitter* const> emitters, std::span<ParticleInstance> instances)
{
	THROW_INTERNAL_ERROR_IF("Particle instances don't fit", CountParticleInstances(emitters) > instances.size());

	std::uint32_t written = 0;

	for (std::size_t emitterIndex = 0; emitterIndex < emitters.size(); emitterIndex++)
	{
		const ParticleEmitter& emitter = *emitters[emitterIndex];

		if (!IsParticleBillboard(emitter))
			continue;

		WriteParticleEmitterInstances(emitter, static_cast<std::uint32_t>(emitterIndex), instances.subspan(written));

		written += emitter.GetCount();
	}

	return written;
}

void WriteParticleEmitterInstances(const ParticleEmitter& emitter, std::uint32_t emitterIndex, std::span<ParticleInstance> instances)
{
	const std::uint32_t count = emitter.GetCount();

	THROW_INTERNAL_ERROR_IF("Particle instances don't fit", count > instances.size());

	DirectX::XMFLOAT4X4 m;
	DirectX::XMStoreFloat4x4(&m, emitter.GetSimulationTransform());

	const auto get = [&](ParticleAttribute attribute) { return emitter.Get(attribute).data(); };

	const float* const x = get(ParticleAttribute::PositionX);
	const float* const y = get(ParticleAttribute::PositionY);
	const float* const z = get(ParticleAttribute::PositionZ);
	const float* const velocityX = get(ParticleAttribute::VelocityX);
	const float* const velocityY = get(ParticleAttribute::VelocityY);
	const float* const velocityZ = get(ParticleAttribute::VelocityZ);
	const float* const speedFactor = get(ParticleAttribute::SpeedFactor);
	const float* const size = get(ParticleAttribute::Size);
	const float* const rotation = get(ParticleAttribute::Rotation);
	const float* const red = get(ParticleAttribute::Red);
	const float* const green = get(ParticleAttribute::Green);
	const float* const blue = get(ParticleAttribute::Blue);
	const float* const alpha = get(ParticleAttribute::Alpha);
	const float* const frame = get(ParticleAttribute::Frame);
	const float* const normalizedAge = get(ParticleAttribute::NormalizedAge);

	ParticleInstance* const output = instances.data();

	for (std::uint32_t i = 0; i < count; i++)
	{
		const float vx = velocityX[i] * speedFactor[i];
		const float vy = velocityY[i] * speedFactor[i];
		const float vz = velocityZ[i] * speedFactor[i];

		ParticleInstance instance;
		instance.position = {
			x[i] * m._11 + y[i] * m._21 + z[i] * m._31 + m._41,
			x[i] * m._12 + y[i] * m._22 + z[i] * m._32 + m._42,
			x[i] * m._13 + y[i] * m._23 + z[i] * m._33 + m._43 };
		instance.size = size[i];
		instance.velocity = {
			vx * m._11 + vy * m._21 + vz * m._31,
			vx * m._12 + vy * m._22 + vz * m._32,
			vx * m._13 + vy * m._23 + vz * m._33 };
		instance.rotation = rotation[i];
		instance.color = ToByte(red[i]) | (ToByte(green[i]) << 8) | (ToByte(blue[i]) << 16) | (ToByte(alpha[i]) << 24);
		instance.frame = frame[i];
		instance.normalizedAge = normalizedAge[i];
		instance.emitterIndex = emitterIndex;

		output[i] = instance;
	}
}
