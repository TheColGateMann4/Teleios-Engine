#include "ParticleSimulation.h"

#include <cmath>

namespace
{
	constexpr int lastSample = static_cast<int>(particleCurveSampleCount) - 1;

	inline float SampleCurve(const ParticleCurve::Samples& samples, float time)
	{
		float position = time * static_cast<float>(lastSample);
		position = position > 0.0f ? position : 0.0f;
		position = position < static_cast<float>(lastSample) ? position : static_cast<float>(lastSample);

		int index = static_cast<int>(position);
		index = index < lastSample - 1 ? index : lastSample - 1;

		const std::size_t first = static_cast<std::size_t>(index);

		return samples[first] + (samples[first + 1] - samples[first]) * (position - static_cast<float>(index));
	}

	// close to sin(2 pi turns), without a call so that loops over it can be vectorized
	inline float SineOfTurns(float turns)
	{
		turns -= static_cast<float>(static_cast<int>(turns + 16384.5f) - 16384);

		const float y = turns * (8.0f - 16.0f * std::fabs(turns));
		return y + 0.225f * (y * std::fabs(y) - y);
	}
}

namespace ParticleSimulation
{
	Integration GetIntegration(float deltaTime, float drag)
	{
		const double time = deltaTime;

		if (drag <= 1e-4f)
			return { 1.0f, deltaTime, deltaTime, static_cast<float>(0.5 * time * time) };

		const double decay = std::exp(-drag * time);
		const double velocityTime = (1.0 - decay) / drag;

		return {
			static_cast<float>(decay),
			static_cast<float>(velocityTime),
			static_cast<float>(velocityTime),
			static_cast<float>((time - velocityTime) / drag) };
	}

	void Age(float* __restrict age, float* __restrict normalizedAge, const float* __restrict lifetime, float deltaTime, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
		{
			age[i] += deltaTime;
			normalizedAge[i] = age[i] / lifetime[i];
		}
	}

	void Sample(float* __restrict result, const float* __restrict normalizedAge, const ParticleCurve::Samples& samples, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
			result[i] = SampleCurve(samples, normalizedAge[i]);
	}

	void SampleScaled(float* __restrict result, const float* __restrict scale, const float* __restrict normalizedAge, const ParticleCurve::Samples& samples, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
			result[i] = scale[i] * SampleCurve(samples, normalizedAge[i]);
	}

	void Integrate(float* __restrict position, float* __restrict velocity, const float* __restrict speedFactor, const Integration& integration, float acceleration, std::size_t count)
	{
		const float decay = integration.velocityDecay;
		const float velocityStep = acceleration * integration.velocityFromAcceleration;
		const float positionStep = acceleration * integration.positionFromAcceleration;
		const float positionTime = integration.positionFromVelocity;

		for (std::size_t i = 0; i < count; i++)
		{
			position[i] += (velocity[i] * positionTime + positionStep) * speedFactor[i];
			velocity[i] = velocity[i] * decay + velocityStep;
		}
	}

	void AddAcceleration(float* __restrict position, float* __restrict velocity, const float* __restrict speedFactor, const float* __restrict acceleration,
		const Integration& integration, std::size_t count)
	{
		const float velocityTime = integration.velocityFromAcceleration;
		const float positionTime = integration.positionFromAcceleration;

		for (std::size_t i = 0; i < count; i++)
		{
			position[i] += acceleration[i] * positionTime * speedFactor[i];
			velocity[i] += acceleration[i] * velocityTime;
		}
	}

	void Noise(float* __restrict accelerationX, float* __restrict accelerationY, float* __restrict accelerationZ,
		const float* __restrict positionX, const float* __restrict positionY, const float* __restrict positionZ,
		float frequency, float time, float strength, std::size_t count)
	{
		const float turns = frequency / DirectX::XM_2PI;
		const float shift = time / DirectX::XM_2PI;
		const float scale = strength * 0.5f;

		for (std::size_t i = 0; i < count; i++)
		{
			const float x = positionX[i] * turns + shift;
			const float y = positionY[i] * turns + shift * 1.31f;
			const float z = positionZ[i] * turns + shift * 0.77f;

			// cosine is sine a quarter turn later
			accelerationX[i] = (SineOfTurns(z) + SineOfTurns(y + 0.25f)) * scale;
			accelerationY[i] = (SineOfTurns(x) + SineOfTurns(z + 0.25f)) * scale;
			accelerationZ[i] = (SineOfTurns(y) + SineOfTurns(x + 0.25f)) * scale;
		}
	}

	void Rotate(float* __restrict rotation, const float* __restrict angularSpeed, float deltaTime, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
			rotation[i] += angularSpeed[i] * deltaTime;
	}

	void Frames(float* __restrict frame, const float* __restrict startFrame, const float* __restrict time, float framesPerUnit, float frameCount, std::size_t count)
	{
		const float inverseCount = 1.0f / frameCount;

		for (std::size_t i = 0; i < count; i++)
		{
			const float value = startFrame[i] + time[i] * framesPerUnit;
			const float wrapped = value - frameCount * static_cast<float>(static_cast<int>(value * inverseCount));

			// rounding can take off one frame count too much
			frame[i] = wrapped < 0.0f ? wrapped + frameCount : wrapped;
		}
	}

	void Collide(float* positionX, float* positionY, float* positionZ, float* velocityX, float* velocityY, float* velocityZ,
		float* age, const float* lifetime, const float* size, const Collision& collision, std::size_t count)
	{
		using namespace DirectX;

		// four at a time by hand, the compiler does not vectorize this many conditions
		const XMVECTOR normalX = XMVectorReplicate(collision.normalX);
		const XMVECTOR normalY = XMVectorReplicate(collision.normalY);
		const XMVECTOR normalZ = XMVectorReplicate(collision.normalZ);
		const XMVECTOR offset = XMVectorReplicate(collision.offset);
		const XMVECTOR radiusPerSize = XMVectorReplicate(collision.radiusPerSize);
		const XMVECTOR keep = XMVectorReplicate(collision.keep);
		const XMVECTOR bounce = XMVectorReplicate(collision.bounce);
		const XMVECTOR loss = XMVectorReplicate(collision.lifetimeLoss);
		const XMVECTOR restingSpeed = XMVectorReplicate(-collision.hitSpeed);
		const XMVECTOR kill = collision.kill > 0.0f ? XMVectorTrueInt() : XMVectorFalseInt();
		const XMVECTOR zero = XMVectorZero();

		const auto collideFour = [&](float* x, float* y, float* z, float* vx, float* vy, float* vz, float* ages, const float* lifetimes, const float* sizes)
			{
				const auto load = [](const float* values) { return XMLoadFloat4(reinterpret_cast<const XMFLOAT4*>(values)); };
				const auto store = [](float* values, FXMVECTOR four) { XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(values), four); };

				const XMVECTOR px = load(x);
				const XMVECTOR py = load(y);
				const XMVECTOR pz = load(z);

				XMVECTOR distance = XMVectorMultiply(px, normalX);
				distance = XMVectorMultiplyAdd(py, normalY, distance);
				distance = XMVectorMultiplyAdd(pz, normalZ, distance);
				distance = XMVectorSubtract(XMVectorSubtract(distance, offset), XMVectorMultiply(load(sizes), radiusPerSize));

				const XMVECTOR depth = XMVectorMin(distance, zero);
				store(x, XMVectorNegativeMultiplySubtract(normalX, depth, px));
				store(y, XMVectorNegativeMultiplySubtract(normalY, depth, py));
				store(z, XMVectorNegativeMultiplySubtract(normalZ, depth, pz));

				const XMVECTOR oldX = load(vx);
				const XMVECTOR oldY = load(vy);
				const XMVECTOR oldZ = load(vz);

				XMVECTOR speed = XMVectorMultiply(oldX, normalX);
				speed = XMVectorMultiplyAdd(oldY, normalY, speed);
				speed = XMVectorMultiplyAdd(oldZ, normalZ, speed);

				const XMVECTOR contact = XMVectorLess(distance, zero);
				const XMVECTOR response = XMVectorAndInt(contact, XMVectorLess(speed, zero));
				const XMVECTOR towards = XMVectorMultiply(XMVectorMin(speed, zero), bounce);

				// speed along the plane loses friction, speed towards it is turned around
				const auto reflect = [&](FXMVECTOR velocity, FXMVECTOR normal)
					{
						const XMVECTOR along = XMVectorNegativeMultiplySubtract(normal, speed, velocity);
						const XMVECTOR result = XMVectorNegativeMultiplySubtract(normal, towards, XMVectorMultiply(along, keep));
						return XMVectorSelect(velocity, result, response);
					};

				store(vx, reflect(oldX, normalX));
				store(vy, reflect(oldY, normalY));
				store(vz, reflect(oldZ, normalZ));

				const XMVECTOR full = load(lifetimes);
				const XMVECTOR hit = XMVectorAndInt(contact, XMVectorLess(speed, restingSpeed));
				XMVECTOR aged = load(ages);
				aged = XMVectorSelect(aged, XMVectorMultiplyAdd(loss, full, aged), hit);

				store(ages, XMVectorSelect(aged, full, XMVectorAndInt(contact, kill)));
			};

		std::size_t i = 0;

		for (; i + 4 <= count; i += 4)
			collideFour(positionX + i, positionY + i, positionZ + i, velocityX + i, velocityY + i, velocityZ + i, age + i, lifetime + i, size + i);

		if (i == count)
			return;

		// the rest is filled up to four in a copy
		float* const arrays[] = { positionX, positionY, positionZ, velocityX, velocityY, velocityZ, age };
		float values[9][4] = {};
		const std::size_t rest = count - i;

		for (std::size_t k = 0; k < rest; k++)
		{
			for (std::size_t array = 0; array < 7; array++)
				values[array][k] = arrays[array][i + k];

			values[7][k] = lifetime[i + k];
			values[8][k] = size[i + k];
		}

		collideFour(values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8]);

		for (std::size_t k = 0; k < rest; k++)
			for (std::size_t array = 0; array < 7; array++)
				arrays[array][i + k] = values[array][k];
	}

	void Scale(float* __restrict result, const float* __restrict values, float scale, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
			result[i] = values[i] * scale;
	}

	void AddScaledLength(float* __restrict result, const float* __restrict x, const float* __restrict y, const float* __restrict z,
		const float* __restrict factor, float scale, std::size_t count)
	{
		for (std::size_t i = 0; i < count; i++)
			result[i] += std::sqrt(x[i] * x[i] + y[i] * y[i] + z[i] * z[i]) * std::fabs(factor[i]) * scale;
	}

	void Extend(float& min, float& max, const float* values, std::size_t count)
	{
		using namespace DirectX;

		XMVECTOR low = XMVectorReplicate(min);
		XMVECTOR high = XMVectorReplicate(max);

		std::size_t i = 0;

		for (; i + 4 <= count; i += 4)
		{
			const XMVECTOR four = XMLoadFloat4(reinterpret_cast<const XMFLOAT4*>(values + i));
			low = XMVectorMin(low, four);
			high = XMVectorMax(high, four);
		}

		for (; i < count; i++)
		{
			const XMVECTOR one = XMVectorReplicate(values[i]);
			low = XMVectorMin(low, one);
			high = XMVectorMax(high, one);
		}

		XMFLOAT4 lows;
		XMFLOAT4 highs;
		XMStoreFloat4(&lows, low);
		XMStoreFloat4(&highs, high);

		min = std::fmin(std::fmin(lows.x, lows.y), std::fmin(lows.z, lows.w));
		max = std::fmax(std::fmax(highs.x, highs.y), std::fmax(highs.z, highs.w));
	}
}
