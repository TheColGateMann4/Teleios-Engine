#include "ParticleEmitter.h"
#include "ParticleShapes.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <cmath>

using Attribute = ParticleAttribute;

namespace
{
	constexpr std::size_t attributeCount = static_cast<std::size_t>(ParticleAttribute::Count);
	constexpr float gravity = 9.81f;
	constexpr float minLifetime = 1e-3f;
	// slower contacts are resting, they cost no lifetime
	constexpr float hitSpeed = 0.5f;

	float SampleOne(const ParticleCurve::Samples& samples, float normalizedAge)
	{
		float result;
		ParticleSimulation::Sample(&result, &normalizedAge, samples, 1);
		return result;
	}

	DirectX::XMFLOAT3 Lerp(const DirectX::XMFLOAT3& first, const DirectX::XMFLOAT3& second, float factor)
	{
		return {
			first.x + (second.x - first.x) * factor,
			first.y + (second.y - first.y) * factor,
			first.z + (second.z - first.z) * factor };
	}

	// a transform scaled to nothing can't be inverted
	DirectX::XMMATRIX GetInverseRotationScale(const DirectX::XMFLOAT4X4& world)
	{
		using namespace DirectX;

		XMMATRIX matrix = XMLoadFloat4x4(&world);
		matrix.r[3] = g_XMIdentityR3;

		XMVECTOR determinant;
		const XMMATRIX inverse = XMMatrixInverse(&determinant, matrix);

		return std::abs(XMVectorGetX(determinant)) > 1e-12f ? inverse : XMMatrixIdentity();
	}

	bool HasKeys(const ParticleCurve& curve)
	{
		return curve.GetKeyCount() != 0;
	}
}

ParticleEmitter::ParticleEmitter(ParticleEmitterDescription description)
	:
	m_description(std::move(description)),
	m_random(m_description.seed),
	m_capacity(m_description.maxParticles)
{
	THROW_INTERNAL_ERROR_IF("Particle emitter needs maxParticles over 0", m_capacity == 0);
	THROW_INTERNAL_ERROR_IF("Particle emitter needs a duration over 0", !(m_description.duration > 0.0f));
	THROW_INTERNAL_ERROR_IF("Particle flipbook needs columns and rows", m_description.flipbook.columns == 0 || m_description.flipbook.rows == 0);

	m_data.resize(attributeCount * m_capacity);
	m_scratch.resize(3 * static_cast<std::size_t>(m_capacity));

	Prepare();

	if (m_description.render.mode == ParticleRenderMode::Trail)
	{
		m_trailSegments = std::clamp(m_description.render.trailSegments, 1u, maxTrailSegments);
		m_trailPoints.resize(static_cast<std::size_t>(m_trailSegments) * m_capacity);
		m_trailSlots.resize(m_capacity);
		m_trailCounts.resize(m_capacity);

		for (std::uint32_t i = 0; i < m_capacity; i++)
			m_trailSlots[i] = i;
	}

	DirectX::XMStoreFloat4x4(&m_transform, DirectX::XMMatrixIdentity());
}

void ParticleEmitter::Prepare()
{
	m_sizeSamples = m_description.sizeOverLife.Bake();
	m_speedSamples = m_description.speedOverLife.Bake();
	m_colorSamples = m_description.colorOverLife.Bake();

	const ParticleCurve::Samples alpha = m_description.alphaOverLife.Bake();

	for (std::uint32_t i = 0; i < particleCurveSampleCount; i++)
		m_colorSamples[3][i] *= alpha[i];

	m_planes.resize(m_description.collision.planes.size());
}

void ParticleEmitter::SetCountLimit(std::uint32_t limit)
{
	m_countLimit = limit;
}

void ParticleEmitter::Teleport()
{
	m_hasTransform = false;
}

void ParticleEmitter::SetDescription(ParticleEmitterDescription description)
{
	const bool isTrail = description.render.mode == ParticleRenderMode::Trail;
	const bool rebuild = description.maxParticles != m_capacity || description.seed != m_description.seed || description.space != m_description.space ||
		isTrail != (m_trailSegments != 0) || (isTrail && std::clamp(description.render.trailSegments, 1u, maxTrailSegments) != m_trailSegments);

	if (rebuild)
	{
		const bool playing = m_playing;

		*this = ParticleEmitter(std::move(description));

		if (playing)
			Play();

		return;
	}

	THROW_INTERNAL_ERROR_IF("Particle emitter needs a duration over 0", !(description.duration > 0.0f));
	THROW_INTERNAL_ERROR_IF("Particle flipbook needs columns and rows", description.flipbook.columns == 0 || description.flipbook.rows == 0);

	m_description = std::move(description);
	Prepare();
}

void ParticleEmitter::Play()
{
	if (IsEmitting())
		return;

	m_playing = true;
	m_time = -static_cast<double>((std::max)(0.0f, m_description.startDelay));
	m_rateRemainder = 0.0;
}

void ParticleEmitter::Stop()
{
	m_playing = false;
}

void ParticleEmitter::Clear()
{
	m_count = 0;
	m_pending = 0;
	m_trailTimer = 0.0f;
	m_hasTransform = false;
	m_bounds = {};
}

void ParticleEmitter::Emit(std::uint32_t count)
{
	m_pending += (std::min)(count, m_capacity - m_pending);
}

void ParticleEmitter::SetLodFactor(float factor)
{
	m_lodFactor = std::clamp(factor, 0.0f, 1.0f);
}

void ParticleEmitter::Update(float deltaTime, const DirectX::XMMATRIX& worldTransform)
{
	const DirectX::XMFLOAT3 previous = { m_transform._41, m_transform._42, m_transform._43 };
	const bool hadTransform = m_hasTransform;

	DirectX::XMStoreFloat4x4(&m_transform, worldTransform);
	m_hasTransform = true;

	if (IsFinished())
	{
		m_bounds = {};
		return;
	}

	const DirectX::XMFLOAT3 current = { m_transform._41, m_transform._42, m_transform._43 };
	const DirectX::XMFLOAT3 start = hadTransform ? previous : current;

	Frame frame = PrepareFrame(deltaTime, worldTransform);

	if (deltaTime > 0.0f)
		frame.emitterVelocity = { (current.x - start.x) / deltaTime, (current.y - start.y) / deltaTime, (current.z - start.z) / deltaTime };

	const float time = std::clamp(deltaTime, 0.0f, maxStepTime * maxSteps);
	// a little less, so that rounding does not add a step
	const std::uint32_t steps = std::clamp(static_cast<std::uint32_t>(std::ceil(time / maxStepTime - 1e-3f)), 1u, maxSteps);

	for (std::uint32_t i = 0; i < steps; i++)
	{
		Step step;
		step.time = time / static_cast<float>(steps);
		step.startPosition = Lerp(start, current, static_cast<float>(i) / static_cast<float>(steps));
		step.endPosition = Lerp(start, current, static_cast<float>(i + 1) / static_cast<float>(steps));

		Simulate(frame, step);

		// particles asked for by Emit appear where the emitter is now
		if (i + 1 == steps)
		{
			for (; m_pending > 0; m_pending--)
				Spawn(frame, step, 1.0f);
		}
	}

	UpdateAppearance();
	UpdateBounds();
}

bool ParticleEmitter::IsEmitting() const
{
	return m_playing && (m_description.looping || m_time < static_cast<double>(m_description.duration));
}

bool ParticleEmitter::IsFinished() const
{
	return m_count == 0 && m_pending == 0 && !IsEmitting();
}

std::uint32_t ParticleEmitter::GetCount() const
{
	return m_count;
}

const ParticleEmitterDescription& ParticleEmitter::GetDescription() const
{
	return m_description;
}

std::span<const float> ParticleEmitter::Get(ParticleAttribute attribute) const
{
	return { GetArray(attribute), m_count };
}

DirectX::XMMATRIX ParticleEmitter::GetSimulationTransform() const
{
	return m_description.space == ParticleSimulationSpace::Local ? DirectX::XMLoadFloat4x4(&m_transform) : DirectX::XMMatrixIdentity();
}

const ParticleBounds& ParticleEmitter::GetBounds() const
{
	return m_bounds;
}

std::size_t ParticleEmitter::GetMemorySize() const
{
	return m_data.capacity() * sizeof(float) + m_scratch.capacity() * sizeof(float) + m_planes.capacity() * sizeof(Plane) +
		m_trailPoints.capacity() * sizeof(DirectX::XMFLOAT3) + (m_trailSlots.capacity() + m_trailCounts.capacity()) * sizeof(std::uint32_t);
}

std::uint32_t ParticleEmitter::GetTrailPointCount(std::uint32_t particle) const
{
	return m_trailSegments == 0 ? 0 : m_trailCounts[particle];
}

const DirectX::XMFLOAT3& ParticleEmitter::GetTrailPoint(std::uint32_t particle, std::uint32_t age) const
{
	const std::uint32_t index = (m_trailHead + m_trailSegments - age) % m_trailSegments;

	return m_trailPoints[static_cast<std::size_t>(m_trailSlots[particle]) * m_trailSegments + index];
}

float* ParticleEmitter::GetArray(ParticleAttribute attribute)
{
	return m_data.data() + static_cast<std::size_t>(attribute) * m_capacity;
}

const float* ParticleEmitter::GetArray(ParticleAttribute attribute) const
{
	return m_data.data() + static_cast<std::size_t>(attribute) * m_capacity;
}

ParticleEmitter::Frame ParticleEmitter::PrepareFrame(float deltaTime, const DirectX::XMMATRIX& worldTransform)
{
	using namespace DirectX;

	const ParticleForces& forces = m_description.forces;
	const bool local = m_description.space == ParticleSimulationSpace::Local;

	Frame frame = {};
	frame.world = m_transform;

	// gravity and wind are given in world space. Drag pulls towards the wind
	XMVECTOR acceleration = XMVectorSet(forces.wind.x * forces.drag, forces.wind.y * forces.drag - gravity * forces.gravityFactor, forces.wind.z * forces.drag, 0.0f);

	if (local)
		acceleration = XMVector3TransformNormal(acceleration, GetInverseRotationScale(m_transform));

	XMStoreFloat3(&frame.acceleration, XMVectorAdd(acceleration, XMLoadFloat3(&forces.acceleration)));

	for (std::size_t i = 0; i < m_planes.size(); i++)
	{
		const ParticlePlane& source = m_description.collision.planes[i];

		XMVECTOR normal = XMVector3Normalize(XMLoadFloat3(&source.normal));
		float offset = source.offset;
		float scale = 1.0f;

		if (local)
		{
			// the same plane seen from the emitter
			XMMATRIX rotationScale = worldTransform;
			rotationScale.r[3] = g_XMIdentityR3;

			offset -= XMVectorGetX(XMVector3Dot(normal, worldTransform.r[3]));
			normal = XMVector3TransformNormal(normal, XMMatrixTranspose(rotationScale));
			scale = (std::max)(XMVectorGetX(XMVector3Length(normal)), 1e-6f);
			normal = XMVectorScale(normal, 1.0f / scale);
			offset /= scale;
		}

		XMStoreFloat3(&m_planes[i].normal, normal);
		m_planes[i].offset = offset;
		m_planes[i].radiusPerSize = 0.5f * m_description.collision.radiusScale / scale;
	}

	return frame;
}

void ParticleEmitter::Simulate(const Frame& frame, const Step& step)
{
	if (m_count != 0)
	{
		ParticleSimulation::Age(GetArray(Attribute::Age), GetArray(Attribute::NormalizedAge), GetArray(Attribute::Lifetime), step.time, m_count);
		RemoveDead();
		Move(frame, step.time);
	}

	EmitDuringStep(frame, step);

	if (HasKeys(m_description.sizeOverLife))
		ParticleSimulation::SampleScaled(GetArray(Attribute::Size), GetArray(Attribute::StartSize), GetArray(Attribute::NormalizedAge), m_sizeSamples, m_count);

	if (!m_planes.empty() && step.time > 0.0f)
	{
		Collide();
		RemoveDead();
	}

	if (m_trailSegments != 0)
		RecordTrails(step.time);
}

void ParticleEmitter::Move(const Frame& frame, float deltaTime)
{
	const ParticleForces& forces = m_description.forces;
	const ParticleSimulation::Integration integration = ParticleSimulation::GetIntegration(deltaTime, forces.drag);

	float* const speedFactor = GetArray(Attribute::SpeedFactor);

	if (HasKeys(m_description.speedOverLife))
		ParticleSimulation::Sample(speedFactor, GetArray(Attribute::NormalizedAge), m_speedSamples, m_count);

	float* const noiseX = m_scratch.data();
	float* const noiseY = noiseX + m_capacity;
	float* const noiseZ = noiseY + m_capacity;
	const bool noise = forces.noiseStrength != 0.0f;

	// from the positions before the step
	if (noise)
		ParticleSimulation::Noise(noiseX, noiseY, noiseZ, GetArray(Attribute::PositionX), GetArray(Attribute::PositionY), GetArray(Attribute::PositionZ),
			forces.noiseFrequency, static_cast<float>(std::fmod(m_time * forces.noiseSpeed, 1000.0 * DirectX::XM_2PI)), forces.noiseStrength, m_count);

	ParticleSimulation::Integrate(GetArray(Attribute::PositionX), GetArray(Attribute::VelocityX), speedFactor, integration, frame.acceleration.x, m_count);
	ParticleSimulation::Integrate(GetArray(Attribute::PositionY), GetArray(Attribute::VelocityY), speedFactor, integration, frame.acceleration.y, m_count);
	ParticleSimulation::Integrate(GetArray(Attribute::PositionZ), GetArray(Attribute::VelocityZ), speedFactor, integration, frame.acceleration.z, m_count);

	if (noise)
	{
		ParticleSimulation::AddAcceleration(GetArray(Attribute::PositionX), GetArray(Attribute::VelocityX), speedFactor, noiseX, integration, m_count);
		ParticleSimulation::AddAcceleration(GetArray(Attribute::PositionY), GetArray(Attribute::VelocityY), speedFactor, noiseY, integration, m_count);
		ParticleSimulation::AddAcceleration(GetArray(Attribute::PositionZ), GetArray(Attribute::VelocityZ), speedFactor, noiseZ, integration, m_count);
	}

	ParticleSimulation::Rotate(GetArray(Attribute::Rotation), GetArray(Attribute::AngularSpeed), deltaTime, m_count);
}

void ParticleEmitter::EmitDuringStep(const Frame& frame, const Step& step)
{
	// the time of an emitter which is not playing still advances for the noise
	const double start = m_time;
	const double end = start + step.time;
	m_time = end;

	if (!m_playing || step.time <= 0.0f)
		return;

	const double duration = m_description.duration;
	const double from = (std::max)(start, 0.0);
	const double to = m_description.looping ? end : (std::min)(end, duration);

	if (to <= from)
		return;

	auto spawnAt = [&](double time)
		{
			Spawn(frame, step, static_cast<float>(std::clamp((time - start) / step.time, 0.0, 1.0)));
		};

	const double rate = static_cast<double>((std::max)(0.0f, m_description.rate)) * m_lodFactor;

	if (rate > 0.0)
	{
		// particle k is born when the sum reaches k, so they are evenly spaced whatever the steps are
		const double before = m_rateRemainder;
		const double total = before + rate * (to - from);
		const double whole = std::floor(total);
		m_rateRemainder = total - whole;

		// over the capacity there is no room anyway
		const std::uint32_t count = static_cast<std::uint32_t>((std::min)(whole, static_cast<double>(m_capacity)));

		for (std::uint32_t k = 1; k <= count; k++)
			spawnAt(from + (k - before) / rate);
	}

	for (const ParticleBurst& burst : m_description.bursts)
	{
		const std::uint32_t amount = static_cast<std::uint32_t>(static_cast<float>(burst.count) * m_lodFactor + 0.5f);
		const double interval = burst.repeatInterval > 0.0f ? (std::max)(static_cast<double>(burst.repeatInterval), 1e-3) : 0.0;
		const std::uint64_t lastLoop = m_description.looping ? static_cast<std::uint64_t>(to / duration) : 0;

		for (std::uint64_t loop = m_description.looping ? static_cast<std::uint64_t>(from / duration) : 0; loop <= lastLoop; loop++)
		{
			const double loopStart = static_cast<double>(loop) * duration;
			const double first = loopStart + burst.time;

			// the first repeat which is not over
			double repeat = interval > 0.0 ? (std::max)(0.0, std::ceil((from - first) / interval)) : 0.0;

			for (;; repeat += 1.0)
			{
				const double time = first + repeat * interval;

				if (time >= to || time - loopStart >= duration)
					break;

				if (time >= from)
				{
					for (std::uint32_t i = 0; i < amount && m_count < m_capacity; i++)
						spawnAt(time);
				}

				if (interval == 0.0)
					break;
			}
		}
	}
}

void ParticleEmitter::Spawn(const Frame& frame, const Step& step, float fraction)
{
	using namespace DirectX;

	if (m_count >= (std::min)(m_capacity, m_countLimit))
		return;

	const ParticleEmitterDescription& description = m_description;
	const ParticleFlipbook& flipbook = description.flipbook;

	// always drawn in the same order, so that the same seed gives the same particles
	const ParticleSpawnPoint point = SampleParticleShape(description.shape, m_random);
	const float lifetime = (std::max)(minLifetime, m_random.Range(description.lifetime.min, description.lifetime.max));
	const float speed = m_random.Range(description.speed.min, description.speed.max);
	const float size = m_random.Range(description.size.min, description.size.max);
	const float rotation = m_random.Range(description.rotation.min, description.rotation.max);
	const float angularSpeed = m_random.Range(description.angularSpeed.min, description.angularSpeed.max);
	const float colorFactor = m_random.Unit();
	const float startFrame = flipbook.randomStartFrame ? std::floor(m_random.Unit() * static_cast<float>(flipbook.columns * flipbook.rows)) : 0.0f;

	// how long it has lived at the end of the step
	const float lived = (1.0f - fraction) * step.time;

	if (lived >= lifetime)
		return;

	XMVECTOR position = XMLoadFloat3(&point.position);
	XMVECTOR velocity = XMLoadFloat3(&point.direction);

	if (description.space == ParticleSimulationSpace::World)
	{
		const XMMATRIX world = XMLoadFloat4x4(&frame.world);
		const DirectX::XMFLOAT3 origin = Lerp(step.startPosition, step.endPosition, fraction);

		position = XMVectorAdd(XMVector3TransformNormal(position, world), XMLoadFloat3(&origin));
		velocity = XMVectorAdd(
			XMVectorScale(XMVector3Normalize(XMVector3TransformNormal(velocity, world)), speed),
			XMVectorScale(XMLoadFloat3(&frame.emitterVelocity), description.inheritVelocity));
	}
	else
		velocity = XMVectorScale(velocity, speed);

	XMFLOAT3 p;
	XMFLOAT3 v;
	XMStoreFloat3(&p, position);
	XMStoreFloat3(&v, velocity);

	const std::uint32_t index = m_count++;

	if (m_trailSegments != 0)
	{
		m_trailPoints[static_cast<std::size_t>(m_trailSlots[index]) * m_trailSegments + m_trailHead] = p;
		m_trailCounts[index] = 1;
	}

	const float normalizedAge = lived / lifetime;
	const float speedFactor = HasKeys(description.speedOverLife) ? SampleOne(m_speedSamples, normalizedAge) : 1.0f;

	// move for the rest of the step
	const ParticleSimulation::Integration integration = ParticleSimulation::GetIntegration(lived, description.forces.drag);

	ParticleSimulation::Integrate(&p.x, &v.x, &speedFactor, integration, frame.acceleration.x, 1);
	ParticleSimulation::Integrate(&p.y, &v.y, &speedFactor, integration, frame.acceleration.y, 1);
	ParticleSimulation::Integrate(&p.z, &v.z, &speedFactor, integration, frame.acceleration.z, 1);

	const auto set = [&](Attribute attribute, float value) { GetArray(attribute)[index] = value; };

	set(Attribute::PositionX, p.x);
	set(Attribute::PositionY, p.y);
	set(Attribute::PositionZ, p.z);
	set(Attribute::VelocityX, v.x);
	set(Attribute::VelocityY, v.y);
	set(Attribute::VelocityZ, v.z);
	set(Attribute::SpeedFactor, speedFactor);
	set(Attribute::Age, lived);
	set(Attribute::Lifetime, lifetime);
	set(Attribute::NormalizedAge, normalizedAge);
	set(Attribute::StartSize, size);
	set(Attribute::Size, size);
	set(Attribute::Rotation, rotation + angularSpeed * lived);
	set(Attribute::AngularSpeed, angularSpeed);
	set(Attribute::StartRed, description.color.min.x + (description.color.max.x - description.color.min.x) * colorFactor);
	set(Attribute::StartGreen, description.color.min.y + (description.color.max.y - description.color.min.y) * colorFactor);
	set(Attribute::StartBlue, description.color.min.z + (description.color.max.z - description.color.min.z) * colorFactor);
	set(Attribute::StartAlpha, description.color.min.w + (description.color.max.w - description.color.min.w) * colorFactor);
	set(Attribute::StartFrame, startFrame);
}

void ParticleEmitter::RemoveDead()
{
	const float* const age = GetArray(Attribute::Age);
	const float* const lifetime = GetArray(Attribute::Lifetime);

	for (std::uint32_t i = 0; i < m_count;)
	{
		if (age[i] < lifetime[i])
		{
			i++;
			continue;
		}

		// the last one takes its place and is tested next
		const std::uint32_t last = --m_count;

		for (std::size_t offset = 0; offset < m_data.size(); offset += m_capacity)
			m_data[offset + i] = m_data[offset + last];

		if (m_trailSegments != 0)
		{
			std::swap(m_trailSlots[i], m_trailSlots[last]);
			m_trailCounts[i] = m_trailCounts[last];
		}
	}
}

void ParticleEmitter::Collide()
{
	const ParticleCollision& description = m_description.collision;

	ParticleSimulation::Collision collision = {};
	collision.keep = 1.0f - description.friction;
	collision.bounce = description.bounce;
	collision.lifetimeLoss = description.lifetimeLoss;
	collision.kill = description.kill ? 1.0f : 0.0f;
	collision.hitSpeed = hitSpeed;

	for (const Plane& plane : m_planes)
	{
		collision.normalX = plane.normal.x;
		collision.normalY = plane.normal.y;
		collision.normalZ = plane.normal.z;
		collision.offset = plane.offset;
		collision.radiusPerSize = plane.radiusPerSize;

		ParticleSimulation::Collide(GetArray(Attribute::PositionX), GetArray(Attribute::PositionY), GetArray(Attribute::PositionZ),
			GetArray(Attribute::VelocityX), GetArray(Attribute::VelocityY), GetArray(Attribute::VelocityZ),
			GetArray(Attribute::Age), GetArray(Attribute::Lifetime), GetArray(Attribute::Size), collision, m_count);
	}
}

void ParticleEmitter::RecordTrails(float deltaTime)
{
	const float interval = (std::max)(m_description.render.trailDuration / static_cast<float>(m_trailSegments), 1e-3f);

	m_trailTimer += deltaTime;

	// at most one point for each step
	if (m_trailTimer < interval)
		return;

	m_trailTimer = std::fmod(m_trailTimer, interval);
	m_trailHead = (m_trailHead + 1) % m_trailSegments;

	const float* const x = GetArray(Attribute::PositionX);
	const float* const y = GetArray(Attribute::PositionY);
	const float* const z = GetArray(Attribute::PositionZ);

	for (std::uint32_t i = 0; i < m_count; i++)
	{
		m_trailPoints[static_cast<std::size_t>(m_trailSlots[i]) * m_trailSegments + m_trailHead] = { x[i], y[i], z[i] };
		m_trailCounts[i] = (std::min)(m_trailCounts[i] + 1, m_trailSegments);
	}
}

void ParticleEmitter::UpdateAppearance()
{
	const float* const normalizedAge = GetArray(Attribute::NormalizedAge);

	const Attribute start[] = { Attribute::StartRed, Attribute::StartGreen, Attribute::StartBlue, Attribute::StartAlpha };
	const Attribute result[] = { Attribute::Red, Attribute::Green, Attribute::Blue, Attribute::Alpha };

	for (std::size_t channel = 0; channel < 4; channel++)
		ParticleSimulation::SampleScaled(GetArray(result[channel]), GetArray(start[channel]), normalizedAge, m_colorSamples[channel], m_count);

	const ParticleFlipbook& flipbook = m_description.flipbook;
	const float frames = static_cast<float>(flipbook.columns * flipbook.rows);
	const bool overLife = flipbook.mode == ParticleFlipbookMode::OverLife;

	ParticleSimulation::Frames(GetArray(Attribute::Frame), GetArray(Attribute::StartFrame), overLife ? normalizedAge : GetArray(Attribute::Age),
		overLife ? frames : flipbook.framesPerSecond, frames, m_count);
}

void ParticleEmitter::UpdateBounds()
{
	using namespace DirectX;

	m_bounds = {};

	if (m_count == 0)
		return;

	XMFLOAT3 min = m_bounds.min;
	XMFLOAT3 max = m_bounds.max;

	ParticleSimulation::Extend(min.x, max.x, GetArray(Attribute::PositionX), m_count);
	ParticleSimulation::Extend(min.y, max.y, GetArray(Attribute::PositionY), m_count);
	ParticleSimulation::Extend(min.z, max.z, GetArray(Attribute::PositionZ), m_count);

	// how far the drawing of a particle reaches from its position
	const ParticleRenderSettings& render = m_description.render;
	float* const reach = m_scratch.data();

	float perSize = 0.7072f;	// corner of a turned quad

	if (render.mode == ParticleRenderMode::Mesh)
		perSize = 1.0f;			// mesh which fits in a sphere of radius 1
	else if (render.mode == ParticleRenderMode::Trail)
	{
		const ParticleCurve::Samples width = render.trailWidth.Bake();
		perSize *= (std::max)(1.0f, *std::max_element(width.begin(), width.end()));
	}

	ParticleSimulation::Scale(reach, GetArray(Attribute::Size), perSize, m_count);

	if (render.mode == ParticleRenderMode::StretchedBillboard)
		ParticleSimulation::AddScaledLength(reach, GetArray(Attribute::VelocityX), GetArray(Attribute::VelocityY), GetArray(Attribute::VelocityZ),
			GetArray(Attribute::SpeedFactor), std::abs(render.stretchPerSpeed), m_count);

	float lowest = 0.0f;
	float largest = 0.0f;
	ParticleSimulation::Extend(lowest, largest, reach, m_count);

	if (m_trailSegments != 0)
	{
		XMVECTOR low = XMLoadFloat3(&min);
		XMVECTOR high = XMLoadFloat3(&max);

		for (std::uint32_t i = 0; i < m_count; i++)
		{
			for (std::uint32_t age = 0; age < m_trailCounts[i]; age++)
			{
				const XMVECTOR point = XMLoadFloat3(&GetTrailPoint(i, age));
				low = XMVectorMin(low, point);
				high = XMVectorMax(high, point);
			}
		}

		XMStoreFloat3(&min, low);
		XMStoreFloat3(&max, high);
	}

	if (m_description.space == ParticleSimulationSpace::Local)
	{
		const XMMATRIX world = XMLoadFloat4x4(&m_transform);
		const XMVECTOR center = XMVectorScale(XMVectorAdd(XMLoadFloat3(&min), XMLoadFloat3(&max)), 0.5f);
		const XMVECTOR half = XMVectorScale(XMVectorSubtract(XMLoadFloat3(&max), XMLoadFloat3(&min)), 0.5f);

		const XMVECTOR worldCenter = XMVector3Transform(center, world);
		XMVECTOR worldHalf = XMVectorMultiply(XMVectorSplatX(half), XMVectorAbs(world.r[0]));
		worldHalf = XMVectorMultiplyAdd(XMVectorSplatY(half), XMVectorAbs(world.r[1]), worldHalf);
		worldHalf = XMVectorMultiplyAdd(XMVectorSplatZ(half), XMVectorAbs(world.r[2]), worldHalf);

		XMStoreFloat3(&min, XMVectorSubtract(worldCenter, worldHalf));
		XMStoreFloat3(&max, XMVectorAdd(worldCenter, worldHalf));
	}

	m_bounds.min = { min.x - largest, min.y - largest, min.z - largest };
	m_bounds.max = { max.x + largest, max.y + largest, max.z + largest };
}
