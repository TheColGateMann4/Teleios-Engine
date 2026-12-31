#pragma once
#include "ParticleDescription.h"
#include "ParticleRandom.h"
#include "ParticleSimulation.h"

#include <DirectXMath.h>

#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// per particle values, each in its own array
enum class ParticleAttribute
{
	PositionX, PositionY, PositionZ,	// in simulation space, see GetSimulationTransform
	VelocityX, VelocityY, VelocityZ,	// times SpeedFactor this is the movement
	SpeedFactor,
	Age,
	Lifetime,
	NormalizedAge,						// 0 to 1
	StartSize,
	Size,
	Rotation,
	AngularSpeed,
	StartRed, StartGreen, StartBlue, StartAlpha,
	Red, Green, Blue, Alpha,
	StartFrame,
	Frame,								// flipbook frame, the fraction is the way to the next one

	Count
};

// world space box, empty while min is above max
struct ParticleBounds
{
	DirectX::XMFLOAT3 min = { FLT_MAX, FLT_MAX, FLT_MAX };
	DirectX::XMFLOAT3 max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

	bool IsEmpty() const
	{
		return min.x > max.x;
	}
};

// simulation of one emitter. All memory is allocated by the constructor. Emitters don't share anything
class ParticleEmitter
{
public:
	static constexpr float maxStepTime = 1.0f / 30.0f;
	static constexpr std::uint32_t maxSteps = 4;			// time beyond these is dropped
	static constexpr std::uint32_t maxTrailSegments = 64;

public:
	// stopped until Play is called
	ParticleEmitter(ParticleEmitterDescription description);

public: // Control
	// starts from the beginning, does nothing while already emitting
	void Play();
	// no new particles, the existing ones live on
	void Stop();
	// removes all particles
	void Clear();
	// spawned by the next Update, also while stopped. Those over the limit are dropped
	void Emit(std::uint32_t count);
	// part of the particles to emit, see GetParticleLodFactor
	void SetLodFactor(float factor);
	// no more particles are born while this many are alive, also below maxParticles
	void SetCountLimit(std::uint32_t limit);
	// forgets the old position, so that a jump does not spread particles over the way
	void Teleport();
	// takes new values. The particles stay, unless the capacity, seed, space or trails change
	void SetDescription(ParticleEmitterDescription description);

	void Update(float deltaTime, const DirectX::XMMATRIX& worldTransform);

public: // State
	bool IsEmitting() const;
	// nothing left and nothing to come
	bool IsFinished() const;

	std::uint32_t GetCount() const;
	const ParticleEmitterDescription& GetDescription() const;
	// one value for each particle. The order changes when particles die
	std::span<const float> Get(ParticleAttribute attribute) const;
	// from simulation space to world space, identity for world space emitters
	DirectX::XMMATRIX GetSimulationTransform() const;
	// contains the particles with their sizes and trails
	const ParticleBounds& GetBounds() const;
	std::size_t GetMemorySize() const;

public: // Trails, only with ParticleRenderMode::Trail. The head of a trail is the position of its particle
	std::uint32_t GetTrailPointCount(std::uint32_t particle) const;
	// age 0 is the newest point. In simulation space
	const DirectX::XMFLOAT3& GetTrailPoint(std::uint32_t particle, std::uint32_t age) const;

private:
	// what stays the same during one Update
	struct Frame
	{
		DirectX::XMFLOAT4X4 world;
		DirectX::XMFLOAT3 acceleration;			// in simulation space
		DirectX::XMFLOAT3 emitterVelocity;
	};

	struct Step
	{
		float time = 0.0f;
		DirectX::XMFLOAT3 startPosition;		// of the emitter
		DirectX::XMFLOAT3 endPosition;
	};

	struct Plane
	{
		DirectX::XMFLOAT3 normal;
		float offset;
		float radiusPerSize;
	};

private:
	// everything which is derived from the description and does not depend on the particles
	void Prepare();

	float* GetArray(ParticleAttribute attribute);
	const float* GetArray(ParticleAttribute attribute) const;

	Frame PrepareFrame(float deltaTime, const DirectX::XMMATRIX& worldTransform);
	void Simulate(const Frame& frame, const Step& step);
	void Move(const Frame& frame, float deltaTime);
	void EmitDuringStep(const Frame& frame, const Step& step);
	// 'fraction' is the time of birth within the step, 0 to 1
	void Spawn(const Frame& frame, const Step& step, float fraction);
	void RemoveDead();
	void Collide();
	void RecordTrails(float deltaTime);
	void UpdateAppearance();
	void UpdateBounds();

private:
	ParticleEmitterDescription m_description;
	ParticleRandom m_random;

	std::uint32_t m_count = 0;
	std::uint32_t m_capacity = 0;
	std::uint32_t m_countLimit = UINT32_MAX;
	std::vector<float> m_data;					// one block of m_capacity values for each attribute
	std::vector<float> m_scratch;				// three blocks

	ParticleCurve::Samples m_sizeSamples;
	ParticleCurve::Samples m_speedSamples;
	ParticleGradient::Samples m_colorSamples;	// alpha includes alphaOverLife

	std::vector<Plane> m_planes;

	std::uint32_t m_trailSegments = 0;			// 0 without trails
	std::uint32_t m_trailHead = 0;
	float m_trailTimer = 0.0f;
	std::vector<DirectX::XMFLOAT3> m_trailPoints;
	std::vector<std::uint32_t> m_trailSlots;	// which block of points a particle uses
	std::vector<std::uint32_t> m_trailCounts;

	bool m_playing = false;
	double m_time = 0.0;						// since Play, negative during the start delay
	double m_rateRemainder = 0.0;
	std::uint32_t m_pending = 0;
	float m_lodFactor = 1.0f;

	bool m_hasTransform = false;
	DirectX::XMFLOAT4X4 m_transform;
	ParticleBounds m_bounds;
};
