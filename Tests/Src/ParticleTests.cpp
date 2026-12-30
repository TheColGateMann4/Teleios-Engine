// particle simulation and sorting. None of it needs a GPU
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleSorting.h"
#include "Particles/ParticleShapes.h"
#include "Error/ErrorHandler.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace
{
	using namespace DirectX;
	using Attribute = ParticleAttribute;

	constexpr float frameTime = 1.0f / 60.0f;

	// still particles from one point which live long
	ParticleEmitterDescription MakeDescription()
	{
		ParticleEmitterDescription description;
		description.maxParticles = 1000;
		description.rate = 0.0f;
		description.lifetime = { 100.0f, 100.0f };
		description.speed = { 0.0f, 0.0f };
		return description;
	}

	void Run(ParticleEmitter& emitter, float time, float step, const XMMATRIX& transform = XMMatrixIdentity())
	{
		const int steps = static_cast<int>(time / step + 0.5f);

		for (int i = 0; i < steps; i++)
			emitter.Update(step, transform);
	}

	float Value(const ParticleEmitter& emitter, Attribute attribute, std::size_t particle = 0)
	{
		return emitter.Get(attribute)[particle];
	}

	XMFLOAT3 Position(const ParticleEmitter& emitter, std::size_t particle = 0)
	{
		return { Value(emitter, Attribute::PositionX, particle), Value(emitter, Attribute::PositionY, particle), Value(emitter, Attribute::PositionZ, particle) };
	}

	float Length(const XMFLOAT3& vector)
	{
		return std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
	}

	// spawns one particle at the transform, without moving it
	void Spawn(ParticleEmitter& emitter, std::uint32_t count = 1, const XMMATRIX& transform = XMMatrixIdentity())
	{
		emitter.Emit(count);
		emitter.Update(0.0f, transform);
	}
}

TEST_SUITE("Particles")
{
	TEST_CASE("Rate does not depend on the frame time")
	{
		for (const float step : { 1.0f / 240.0f, 1.0f / 60.0f, 1.0f / 30.0f, 0.1f })
		{
			ParticleEmitterDescription description = MakeDescription();
			description.rate = 100.0f;

			ParticleEmitter emitter(description);
			emitter.Play();
			Run(emitter, 2.0f, step);

			CHECK(emitter.GetCount() >= 199);
			CHECK(emitter.GetCount() <= 201);
		}
	}

	TEST_CASE("A long frame is cut off after four steps")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.rate = 300.0f;

		ParticleEmitter emitter(description);
		emitter.Play();
		emitter.Update(10.0f, XMMatrixIdentity());

		CHECK(emitter.GetCount() >= 39);
		CHECK(emitter.GetCount() <= 41);
	}

	TEST_CASE("Particles of a moving emitter are spread along its way")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.rate = 100.0f;

		ParticleEmitter emitter(description);
		emitter.Play();
		emitter.Update(0.0f, XMMatrixIdentity());
		emitter.Update(0.1f, XMMatrixTranslation(10.0f, 0.0f, 0.0f));

		REQUIRE(emitter.GetCount() >= 9);

		std::vector<float> positions(emitter.Get(Attribute::PositionX).begin(), emitter.Get(Attribute::PositionX).end());
		std::sort(positions.begin(), positions.end());

		for (std::size_t i = 1; i < positions.size(); i++)
			CHECK(positions[i] - positions[i - 1] == doctest::Approx(1.0f).epsilon(0.01));
	}

	TEST_CASE("Bursts and their repeats")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.duration = 1.0f;
		description.looping = false;
		description.bursts = { { 0.0f, 5, 0.0f }, { 0.25f, 10, 0.25f } };

		ParticleEmitter emitter(description);
		emitter.Play();
		emitter.Update(0.01f, XMMatrixIdentity());
		CHECK(emitter.GetCount() == 5);

		Run(emitter, 2.0f, 0.01f);
		CHECK(emitter.GetCount() == 35);	// at 0.25, 0.5 and 0.75
	}

	TEST_CASE("Bursts come again in each loop, start delay")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.duration = 0.5f;
		description.startDelay = 0.2f;
		description.bursts = { { 0.0f, 3, 0.0f } };

		ParticleEmitter emitter(description);
		emitter.Play();
		Run(emitter, 0.15f, 0.01f);
		CHECK(emitter.GetCount() == 0);

		Run(emitter, 1.1f, 0.01f);
		CHECK(emitter.GetCount() == 9);
	}

	TEST_CASE("One shot finishes, stop lets particles live on")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.duration = 0.1f;
		description.looping = false;
		description.lifetime = { 0.5f, 0.5f };
		description.bursts = { { 0.0f, 20, 0.0f } };

		ParticleEmitter emitter(description);
		CHECK(emitter.IsFinished());

		emitter.Play();
		CHECK_FALSE(emitter.IsFinished());
		Run(emitter, 0.3f, frameTime);
		CHECK(emitter.GetCount() == 20);
		CHECK_FALSE(emitter.IsEmitting());
		CHECK_FALSE(emitter.IsFinished());

		Run(emitter, 0.4f, frameTime);
		CHECK(emitter.IsFinished());
		CHECK(emitter.GetBounds().IsEmpty());

		emitter.Play();
		emitter.Update(frameTime, XMMatrixIdentity());
		emitter.Stop();
		CHECK(emitter.GetCount() == 20);
		CHECK_FALSE(emitter.IsFinished());

		emitter.Clear();
		CHECK(emitter.IsFinished());
	}

	TEST_CASE("The limit holds and removal keeps the others")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.maxParticles = 50;
		description.rate = 1000.0f;
		description.lifetime = { 0.1f, 1.0f };

		ParticleEmitter emitter(description);
		emitter.Play();
		emitter.Emit(10000);

		for (int i = 0; i < 120; i++)
		{
			emitter.Update(frameTime, XMMatrixIdentity());
			CHECK(emitter.GetCount() <= 50);

			for (std::size_t particle = 0; particle < emitter.GetCount(); particle++)
				CHECK(Value(emitter, Attribute::Age, particle) < Value(emitter, Attribute::Lifetime, particle));
		}

		CHECK(emitter.GetCount() >= 40);
	}

	TEST_CASE("Shapes stay inside")
	{
		ParticleRandom random(7);

		ParticleShape shape;
		shape.radius = 2.0f;
		shape.angle = 0.5f;
		shape.length = 3.0f;
		shape.halfExtents = { 1.0f, 2.0f, 3.0f };

		const ParticleShapeType types[] = { ParticleShapeType::Point, ParticleShapeType::Sphere, ParticleShapeType::Hemisphere, ParticleShapeType::Cone,
			ParticleShapeType::Box, ParticleShapeType::Circle, ParticleShapeType::Edge };

		for (const ParticleShapeType type : types)
		{
			for (const ParticleShapeSource source : { ParticleShapeSource::Volume, ParticleShapeSource::Surface })
			{
				shape.type = type;
				shape.source = source;
				const bool surface = source == ParticleShapeSource::Surface;
				bool inside = true;

				for (int i = 0; i < 500; i++)
				{
					const ParticleSpawnPoint point = SampleParticleShape(shape, random);
					const XMFLOAT3& p = point.position;
					const float flat = std::sqrt(p.x * p.x + p.z * p.z);
					constexpr float e = 1e-3f;

					inside &= std::abs(Length(point.direction) - 1.0f) < e;

					switch (type)
					{
						case ParticleShapeType::Point:
							inside &= Length(p) == 0.0f;
							break;
						case ParticleShapeType::Hemisphere:
							inside &= p.y >= -e;
							[[fallthrough]];
						case ParticleShapeType::Sphere:
							inside &= surface ? std::abs(Length(p) - 2.0f) < e : Length(p) <= 2.0f + e;
							break;
						case ParticleShapeType::Cone:
						{
							const float radius = 2.0f + p.y * std::tan(0.5f);
							inside &= p.y >= -e && p.y <= 3.0f + e && (surface ? std::abs(flat - radius) < e : flat <= radius + e);
							break;
						}
						case ParticleShapeType::Box:
						{
							inside &= std::abs(p.x) <= 1.0f + e && std::abs(p.y) <= 2.0f + e && std::abs(p.z) <= 3.0f + e;

							if (surface)
								inside &= std::abs(p.x) > 1.0f - e || std::abs(p.y) > 2.0f - e || std::abs(p.z) > 3.0f - e;
							break;
						}
						case ParticleShapeType::Circle:
							inside &= p.y == 0.0f && (surface ? std::abs(flat - 2.0f) < e : flat <= 2.0f + e);
							break;
						case ParticleShapeType::Edge:
							inside &= p.y == 0.0f && p.z == 0.0f && std::abs(p.x) <= 1.5f + e;
							break;
					}
				}

				CAPTURE(static_cast<int>(type));
				CAPTURE(surface);
				CHECK(inside);
			}
		}
	}

	TEST_CASE("Gravity and drag follow the formula for any frame time")
	{
		for (const float drag : { 0.0f, 2.0f })
		{
			for (const float step : { 1.0f / 120.0f, 1.0f / 30.0f })
			{
				ParticleEmitterDescription description = MakeDescription();
				description.shape.type = ParticleShapeType::Edge;
				description.shape.length = 0.0f;
				description.speed = { 5.0f, 5.0f };
				description.forces.gravityFactor = 1.0f;
				description.forces.drag = drag;

				ParticleEmitter emitter(description);
				Spawn(emitter);
				Run(emitter, 1.0f, step);

				// speed starts at 5 upwards
				float velocity = 5.0f - 9.81f;
				float height = 5.0f - 9.81f * 0.5f;

				if (drag > 0.0f)
				{
					const float limit = -9.81f / drag;
					velocity = limit + (5.0f - limit) * std::exp(-drag);
					height = limit + (5.0f - limit) * (1.0f - std::exp(-drag)) / drag;
				}

				CHECK(Value(emitter, Attribute::VelocityY) == doctest::Approx(velocity).epsilon(0.001));
				CHECK(Value(emitter, Attribute::PositionY) == doctest::Approx(height).epsilon(0.001));
			}
		}
	}

	TEST_CASE("Wind, acceleration and noise")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.forces.drag = 5.0f;
		description.forces.wind = { 3.0f, 0.0f, 0.0f };

		ParticleEmitter windy(description);
		Spawn(windy);
		Run(windy, 5.0f, frameTime);
		CHECK(Value(windy, Attribute::VelocityX) == doctest::Approx(3.0f).epsilon(0.001));

		description.forces = {};
		description.forces.acceleration = { 0.0f, 0.0f, 2.0f };

		ParticleEmitter accelerated(description);
		Spawn(accelerated);
		Run(accelerated, 1.0f, frameTime);
		CHECK(Value(accelerated, Attribute::PositionZ) == doctest::Approx(1.0f).epsilon(0.001));

		description.forces = {};
		description.forces.noiseStrength = 2.0f;

		ParticleEmitter noisy(description);
		Spawn(noisy);
		Run(noisy, 1.0f, frameTime);
		CHECK(Length(Position(noisy)) > 0.05f);
		CHECK(Length(Position(noisy)) < 2.0f);
	}

	TEST_CASE("A plane is never crossed")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.shape.type = ParticleShapeType::Sphere;
		description.speed = { 1.0f, 10.0f };
		description.size = { 0.2f, 0.4f };
		description.forces.gravityFactor = 1.0f;
		description.collision.planes = { { { 0.0f, 1.0f, 0.0f }, -2.0f } };

		for (const ParticleSimulationSpace space : { ParticleSimulationSpace::World, ParticleSimulationSpace::Local })
		{
			description.space = space;
			const XMMATRIX transform = XMMatrixScaling(2.0f, 2.0f, 2.0f) * XMMatrixRotationZ(0.7f) * XMMatrixTranslation(1.0f, 3.0f, 0.0f);

			ParticleEmitter emitter(description);
			Spawn(emitter, 200, transform);
			bool above = true;

			for (int i = 0; i < 300; i++)
			{
				emitter.Update(frameTime, transform);

				for (std::size_t particle = 0; particle < emitter.GetCount(); particle++)
				{
					const XMFLOAT3 position = Position(emitter, particle);
					const float height = XMVectorGetY(XMVector3Transform(XMLoadFloat3(&position), emitter.GetSimulationTransform()));
					above &= height >= -2.0f + Value(emitter, Attribute::Size, particle) * 0.5f - 1e-3f;
				}
			}

			CHECK(above);
			CHECK(emitter.GetCount() == 200);
		}
	}

	TEST_CASE("Bounce, lifetime loss and kill")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.size = { 0.0f, 0.0f };
		description.forces.gravityFactor = 1.0f;
		description.collision.planes = { { { 0.0f, 1.0f, 0.0f }, -1.0f } };
		description.collision.bounce = 0.5f;
		description.collision.lifetimeLoss = 0.25f;

		ParticleEmitter emitter(description);
		Spawn(emitter);

		float speedBefore = 0.0f;

		while (Value(emitter, Attribute::VelocityY) <= 0.0f)
		{
			speedBefore = -Value(emitter, Attribute::VelocityY);
			emitter.Update(frameTime, XMMatrixIdentity());
		}

		CHECK(Value(emitter, Attribute::VelocityY) == doctest::Approx(0.5f * (speedBefore + 9.81f * frameTime)).epsilon(0.001));
		CHECK(Value(emitter, Attribute::Age) > 25.0f);

		description.collision.kill = true;

		ParticleEmitter killed(description);
		Spawn(killed);
		Run(killed, 1.0f, frameTime);
		CHECK(killed.GetCount() == 0);
	}

	TEST_CASE("Curves and gradients")
	{
		ParticleCurve curve;
		curve.Add(1.0f, 0.0f).Add(0.0f, 0.0f).Add(0.5f, 1.0f);

		CHECK(curve.Evaluate(0.25f) == doctest::Approx(0.5f));
		CHECK(curve.Evaluate(2.0f) == 0.0f);
		CHECK(ParticleCurve().Evaluate(0.3f) == 1.0f);

		const ParticleCurve::Samples samples = curve.Bake();
		std::vector<float> ages = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
		std::vector<float> results(ages.size());
		ParticleSimulation::Sample(results.data(), ages.data(), samples, ages.size());

		for (std::size_t i = 0; i < ages.size(); i++)
			CHECK(results[i] == doctest::Approx(curve.Evaluate(ages[i])).epsilon(0.03));

		for (int i = 0; i < 5; i++)
			curve.Add(0.1f, 0.0f);

		CHECK_THROWS_AS(curve.Add(0.2f, 0.0f), ErrorHandler::InternalException);

		ParticleEmitterDescription description = MakeDescription();
		description.lifetime = { 2.0f, 2.0f };
		description.size = { 4.0f, 4.0f };
		description.color = { { 1.0f, 0.5f, 1.0f, 0.8f }, { 1.0f, 0.5f, 1.0f, 0.8f } };
		description.sizeOverLife.Add(0.0f, 0.0f).Add(1.0f, 1.0f);
		description.alphaOverLife.Add(0.0f, 1.0f).Add(1.0f, 0.0f);
		description.colorOverLife.Add(0.0f, { 1.0f, 1.0f, 1.0f, 1.0f }).Add(1.0f, { 0.0f, 1.0f, 1.0f, 1.0f });
		description.speed = { 2.0f, 2.0f };
		description.speedOverLife.Add(0.0f, 0.5f);
		description.shape.type = ParticleShapeType::Edge;
		description.shape.length = 0.0f;
		description.flipbook.columns = 4;
		description.flipbook.rows = 2;

		ParticleEmitter emitter(description);
		Spawn(emitter);
		Run(emitter, 0.5f, frameTime);

		CHECK(Value(emitter, Attribute::Size) == doctest::Approx(1.0f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::Red) == doctest::Approx(0.75f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::Green) == doctest::Approx(0.5f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::Alpha) == doctest::Approx(0.6f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::Frame) == doctest::Approx(2.0f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::PositionY) == doctest::Approx(0.5f).epsilon(0.001));
		CHECK(Value(emitter, Attribute::VelocityY) == doctest::Approx(2.0f));
	}

	TEST_CASE("Flipbook by time wraps around")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.flipbook.columns = 2;
		description.flipbook.rows = 2;
		description.flipbook.mode = ParticleFlipbookMode::FramesPerSecond;
		description.flipbook.framesPerSecond = 10.0f;

		ParticleEmitter emitter(description);
		Spawn(emitter);
		Run(emitter, 0.5f, 0.01f);

		CHECK(Value(emitter, Attribute::Frame) == doctest::Approx(1.0f).epsilon(0.01));
	}

	TEST_CASE("Local and world space")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.forces.gravityFactor = 1.0f;

		const XMMATRIX first = XMMatrixRotationX(XM_PI) * XMMatrixTranslation(1.0f, 0.0f, 0.0f);
		const XMMATRIX second = XMMatrixRotationX(XM_PI) * XMMatrixTranslation(5.0f, 0.0f, 0.0f);

		for (const ParticleSimulationSpace space : { ParticleSimulationSpace::World, ParticleSimulationSpace::Local })
		{
			description.space = space;

			ParticleEmitter emitter(description);
			Spawn(emitter, 1, first);
			Run(emitter, 1.0f, frameTime, second);

			XMFLOAT3 world = Position(emitter);
			XMStoreFloat3(&world, XMVector3Transform(XMLoadFloat3(&world), emitter.GetSimulationTransform()));

			// gravity points down in the world, also inside an emitter which is upside down
			CHECK(world.x == doctest::Approx(space == ParticleSimulationSpace::World ? 1.0f : 5.0f));
			CHECK(world.y == doctest::Approx(-4.905f).epsilon(0.001));

			std::vector<const ParticleEmitter*> emitters = { &emitter };
			std::vector<ParticleInstance> instances(1);
			CHECK(WriteParticleInstances(emitters, instances) == 1);
			CHECK(instances[0].position.x == doctest::Approx(world.x));
			CHECK(instances[0].position.y == doctest::Approx(world.y));
			CHECK(instances[0].color == 0xFFFFFFFF);
		}
	}

	TEST_CASE("Velocity of the emitter is inherited")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.inheritVelocity = 0.5f;

		ParticleEmitter emitter(description);
		emitter.Update(0.0f, XMMatrixIdentity());
		emitter.Emit(1);
		emitter.Update(0.1f, XMMatrixTranslation(1.0f, 0.0f, 0.0f));

		CHECK(Value(emitter, Attribute::VelocityX) == doctest::Approx(5.0f));
		CHECK(Value(emitter, Attribute::PositionX) == doctest::Approx(1.0f));
	}

	TEST_CASE("Bounds contain particles, stretching and trails")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.shape.type = ParticleShapeType::Box;
		description.speed = { 1.0f, 5.0f };
		description.size = { 0.5f, 1.0f };
		description.forces.gravityFactor = 1.0f;
		description.render.trailSegments = 8;
		description.render.trailDuration = 0.4f;

		for (const ParticleRenderMode mode : { ParticleRenderMode::Billboard, ParticleRenderMode::StretchedBillboard, ParticleRenderMode::Trail })
		{
			for (const ParticleSimulationSpace space : { ParticleSimulationSpace::World, ParticleSimulationSpace::Local })
			{
				description.render.mode = mode;
				description.space = space;

				const XMMATRIX transform = XMMatrixRotationZ(0.5f) * XMMatrixTranslation(3.0f, 2.0f, 1.0f);

				ParticleEmitter emitter(description);
				Spawn(emitter, 100, transform);
				Run(emitter, 1.0f, frameTime, transform);

				const ParticleBounds& bounds = emitter.GetBounds();
				bool contained = true;

				const auto check = [&](const XMFLOAT3& local, float reach)
					{
						XMFLOAT3 p;
						XMStoreFloat3(&p, XMVector3Transform(XMLoadFloat3(&local), emitter.GetSimulationTransform()));

						contained &= p.x - reach >= bounds.min.x - 1e-3f && p.y - reach >= bounds.min.y - 1e-3f && p.z - reach >= bounds.min.z - 1e-3f;
						contained &= p.x + reach <= bounds.max.x + 1e-3f && p.y + reach <= bounds.max.y + 1e-3f && p.z + reach <= bounds.max.z + 1e-3f;
					};

				for (std::uint32_t i = 0; i < emitter.GetCount(); i++)
				{
					check(Position(emitter, i), Value(emitter, Attribute::Size, i) * 0.5f);

					if (mode == ParticleRenderMode::Trail)
					{
						REQUIRE(emitter.GetTrailPointCount(i) == 8);

						for (std::uint32_t age = 0; age < 8; age++)
							check(emitter.GetTrailPoint(i, age), 0.0f);
					}
				}

				CHECK(contained);
			}
		}
	}

	TEST_CASE("Trails follow their particle when others die")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.lifetime = { 0.2f, 2.0f };
		description.speed = { 1.0f, 5.0f };
		description.shape.type = ParticleShapeType::Sphere;
		description.shape.radius = 0.0f;
		description.render.mode = ParticleRenderMode::Trail;
		description.render.trailSegments = 4;
		description.render.trailDuration = 0.2f;

		ParticleEmitter emitter(description);
		Spawn(emitter, 100);
		Run(emitter, 1.0f, frameTime);

		REQUIRE(emitter.GetCount() > 10);
		REQUIRE(emitter.GetCount() < 100);

		// particles move straight from the origin, so their points do too
		for (std::uint32_t i = 0; i < emitter.GetCount(); i++)
		{
			const XMFLOAT3 head = Position(emitter, i);
			const XMFLOAT3 tail = emitter.GetTrailPoint(i, 3);
			const float cosine = (head.x * tail.x + head.y * tail.y + head.z * tail.z) / (Length(head) * Length(tail));

			CHECK(cosine > 0.999f);
			CHECK(Length(tail) < Length(head));
		}
	}

	TEST_CASE("The same seed gives the same result")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.rate = 200.0f;
		description.shape.type = ParticleShapeType::Cone;
		description.lifetime = { 0.2f, 1.0f };
		description.speed = { 1.0f, 5.0f };
		description.forces.noiseStrength = 3.0f;

		ParticleEmitter first(description);
		ParticleEmitter second(description);
		description.seed = 2;
		ParticleEmitter other(description);

		for (ParticleEmitter* emitter : { &first, &second, &other })
		{
			emitter->Play();
			Run(*emitter, 1.0f, frameTime);
		}

		REQUIRE(first.GetCount() == second.GetCount());

		for (const Attribute attribute : { Attribute::PositionX, Attribute::PositionY, Attribute::VelocityZ, Attribute::Lifetime })
			CHECK(std::equal(first.Get(attribute).begin(), first.Get(attribute).end(), second.Get(attribute).begin()));

		CHECK(Value(first, Attribute::PositionX) != Value(other, Attribute::PositionX));
	}

	TEST_CASE("Sorting is back to front across emitters")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.shape.type = ParticleShapeType::Box;
		description.shape.halfExtents = { 10.0f, 10.0f, 10.0f };

		ParticleEmitter alpha(description);
		description.render.blend = ParticleBlendMode::Additive;
		description.space = ParticleSimulationSpace::Local;
		description.seed = 2;
		ParticleEmitter additive(description);
		description.render.mode = ParticleRenderMode::Mesh;
		ParticleEmitter mesh(description);

		Spawn(alpha, 400);
		Spawn(mesh, 10);
		Spawn(additive, 300, XMMatrixTranslation(0.0f, 0.0f, 5.0f));

		const std::vector<const ParticleEmitter*> emitters = { &alpha, &mesh, &additive };
		std::vector<ParticleInstance> instances(CountParticleInstances(emitters));
		REQUIRE(instances.size() == 700);
		WriteParticleInstances(emitters, instances);
		CHECK(instances[500].emitterIndex == 2);

		const XMFLOAT3 camera = { 0.0f, 0.0f, -30.0f };
		const XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };

		ParticleSorting sorting;
		const std::span<const std::uint32_t> order = sorting.Sort(emitters, camera, forward);
		REQUIRE(order.size() == 700);

		std::vector<int> seen(700, 0);
		bool ordered = true;

		for (std::size_t i = 0; i < order.size(); i++)
		{
			seen[order[i]]++;

			// depths are cut into 65536 steps over about 25 metres
			if (i != 0)
				ordered &= instances[order[i]].position.z <= instances[order[i - 1]].position.z + 1e-3f;
		}

		CHECK(ordered);
		CHECK(std::count(seen.begin(), seen.end(), 1) == 700);

		// additive particles alone need no order
		const std::vector<const ParticleEmitter*> onlyAdditive = { &additive };
		const std::span<const std::uint32_t> unsorted = sorting.Sort(onlyAdditive, camera, forward);
		REQUIRE(unsorted.size() == 300);
		CHECK(std::is_sorted(unsorted.begin(), unsorted.end()));
		CHECK(sorting.Sort({}, camera, forward).empty());
	}

	TEST_CASE("Level of detail")
	{
		ParticleEmitterDescription description = MakeDescription();
		CHECK(GetParticleLodFactor(description, 1000.0f) == 1.0f);

		description.lodStartDistance = 10.0f;
		description.lodEndDistance = 30.0f;
		CHECK(GetParticleLodFactor(description, 5.0f) == 1.0f);
		CHECK(GetParticleLodFactor(description, 25.0f) == doctest::Approx(0.25f));
		CHECK(GetParticleLodFactor(description, 30.0f) == 0.0f);

		description.rate = 100.0f;
		description.bursts = { { 0.0f, 40, 0.0f } };

		ParticleEmitter emitter(description);
		emitter.SetLodFactor(0.25f);
		emitter.Play();
		Run(emitter, 1.0f, frameTime);

		CHECK(emitter.GetCount() >= 34);
		CHECK(emitter.GetCount() <= 35);
	}

	TEST_CASE("Memory does not grow after the first second")
	{
		ParticleEmitterDescription description = MakeDescription();
		description.rate = 5000.0f;
		description.lifetime = { 0.1f, 0.5f };
		description.render.mode = ParticleRenderMode::Trail;
		description.collision.planes = { {} };

		ParticleEmitter trail(description);
		description.render.mode = ParticleRenderMode::Billboard;
		ParticleEmitter billboard(description);
		trail.Play();
		billboard.Play();

		const std::vector<const ParticleEmitter*> emitters = { &billboard };
		ParticleSorting sorting;
		sorting.Reserve(description.maxParticles);

		const auto measure = [&]() { return trail.GetMemorySize() + billboard.GetMemorySize() + sorting.GetMemorySize(); };
		std::size_t memory = 0;

		for (int i = 0; i < 300; i++)
		{
			trail.Update(frameTime, XMMatrixIdentity());
			billboard.Update(frameTime, XMMatrixIdentity());
			sorting.Sort(emitters, { 0.0f, 0.0f, -5.0f }, { 0.0f, 0.0f, 1.0f });

			if (i == 60)
				memory = measure();
		}

		CHECK(measure() == memory);
	}

	TEST_CASE("Time of 100000 particles")
	{
#ifdef _DEBUG
		constexpr std::uint32_t total = 10000;
#else
		constexpr std::uint32_t total = 100000;
#endif

		// a plain effect, and one which also has noise and a floor
		for (const bool heavy : { false, true })
		{
			for (const std::uint32_t emitterCount : { 1u, 20u })
			{
				ParticleEmitterDescription description;
				description.maxParticles = total / emitterCount;
				description.rate = static_cast<float>(description.maxParticles) / 1.5f;
				description.lifetime = { 1.5f, 2.5f };
				description.speed = { 1.0f, 4.0f };
				description.size = { 0.05f, 0.2f };
				description.shape.type = ParticleShapeType::Sphere;
				description.forces.gravityFactor = 0.2f;
				description.forces.drag = 0.5f;
				description.sizeOverLife.Add(0.0f, 0.5f).Add(1.0f, 1.0f);
				description.alphaOverLife.Add(0.0f, 1.0f).Add(1.0f, 0.0f);
				description.colorOverLife.Add(0.0f, { 1.0f, 1.0f, 1.0f, 1.0f }).Add(1.0f, { 1.0f, 0.3f, 0.1f, 1.0f });

				if (heavy)
				{
					description.forces.noiseStrength = 2.0f;
					description.collision.planes = { { { 0.0f, 1.0f, 0.0f }, -1.0f } };
				}

				std::vector<std::unique_ptr<ParticleEmitter>> owned;
				std::vector<const ParticleEmitter*> emitters;

				for (std::uint32_t i = 0; i < emitterCount; i++)
				{
					description.seed = i + 1;
					owned.push_back(std::make_unique<ParticleEmitter>(description));
					owned.back()->Play();
					owned.back()->Emit(description.maxParticles);
					emitters.push_back(owned.back().get());
				}

				ParticleSorting sorting;
				std::vector<ParticleInstance> instances(total);

				const auto transform = [](std::uint32_t i) { return XMMatrixTranslation(static_cast<float>(i % 5), 0.0f, static_cast<float>(i / 5)); };

				for (int frame = 0; frame < 150; frame++)
					for (std::uint32_t i = 0; i < emitterCount; i++)
						owned[i]->Update(frameTime, transform(i));

				constexpr int frames = 30;
				double update = 0.0;
				double sort = 0.0;
				double write = 0.0;
				std::uint32_t count = 0;

				for (int frame = 0; frame < frames; frame++)
				{
					using Clock = std::chrono::steady_clock;
					const Clock::time_point start = Clock::now();

					for (std::uint32_t i = 0; i < emitterCount; i++)
						owned[i]->Update(frameTime, transform(i));

					const Clock::time_point updated = Clock::now();
					const std::span<const std::uint32_t> order = sorting.Sort(emitters, { 0.0f, 2.0f, -20.0f }, { 0.0f, 0.0f, 1.0f });
					const Clock::time_point sorted = Clock::now();
					count = WriteParticleInstances(emitters, instances);
					const Clock::time_point written = Clock::now();

					REQUIRE(order.size() == count);

					update += std::chrono::duration<double, std::milli>(updated - start).count();
					sort += std::chrono::duration<double, std::milli>(sorted - updated).count();
					write += std::chrono::duration<double, std::milli>(written - sorted).count();
				}

				std::printf("Particles: %u in %u emitters (%s): update %.3f ms, sort %.3f ms, write %.3f ms, sum %.3f ms\n",
					count, emitterCount, heavy ? "noise and floor" : "plain", update / frames, sort / frames, write / frames, (update + sort + write) / frames);

				CHECK(count > total * 9 / 10);

#ifndef _DEBUG
				CHECK((update + sort + write) / frames < 20.0);
#endif
			}
		}
	}
}
