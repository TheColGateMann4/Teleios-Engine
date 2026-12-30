#pragma once
#include "ParticleCurve.h"

#include <cstddef>

// loops over the arrays of ParticleEmitter. They have no branches on the data, so that the compiler can vectorize them
namespace ParticleSimulation
{
	// movement during one step with drag and constant acceleration, exact for any length of the step
	struct Integration
	{
		float velocityDecay;			// v' = v * velocityDecay + a * velocityFromAcceleration
		float velocityFromAcceleration;
		float positionFromVelocity;		// x' = x + v * positionFromVelocity + a * positionFromAcceleration
		float positionFromAcceleration;
	};

	Integration GetIntegration(float deltaTime, float drag);

	void Age(float* age, float* normalizedAge, const float* lifetime, float deltaTime, std::size_t count);

	void Sample(float* result, const float* normalizedAge, const ParticleCurve::Samples& samples, std::size_t count);
	// result = scale * sample
	void SampleScaled(float* result, const float* scale, const float* normalizedAge, const ParticleCurve::Samples& samples, std::size_t count);

	// one axis
	void Integrate(float* position, float* velocity, const float* speedFactor, const Integration& integration, float acceleration, std::size_t count);
	// adds an acceleration which differs between particles, after Integrate
	void AddAcceleration(float* position, float* velocity, const float* speedFactor, const float* acceleration, const Integration& integration, std::size_t count);

	// a swirling field without sources or sinks (ABC flow), each output in -strength..strength
	void Noise(float* accelerationX, float* accelerationY, float* accelerationZ,
		const float* positionX, const float* positionY, const float* positionZ,
		float frequency, float time, float strength, std::size_t count);

	void Rotate(float* rotation, const float* angularSpeed, float deltaTime, std::size_t count);

	void Frames(float* frame, const float* startFrame, const float* time, float framesPerUnit, float frameCount, std::size_t count);

	// a half space which particles stay in
	struct Collision
	{
		float normalX;
		float normalY;
		float normalZ;
		float offset;
		float radiusPerSize;
		float keep;				// of the speed along the plane
		float bounce;
		float lifetimeLoss;
		float kill;				// 1 or 0
		float hitSpeed;			// slower contacts are resting, they cost no lifetime
	};

	// a killed particle gets the age of its lifetime
	void Collide(float* positionX, float* positionY, float* positionZ, float* velocityX, float* velocityY, float* velocityZ,
		float* age, const float* lifetime, const float* size, const Collision& collision, std::size_t count);

	void Scale(float* result, const float* values, float scale, std::size_t count);
	// result += length of (x, y, z) * factor * scale
	void AddScaledLength(float* result, const float* x, const float* y, const float* z, const float* factor, float scale, std::size_t count);

	// extends the range by the values, without one loop for each
	void Extend(float& min, float& max, const float* values, std::size_t count);
}
