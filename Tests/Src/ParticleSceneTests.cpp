// particle effects of a scene: components and ParticleSystem. None of it needs a GPU
#include "TestApplication.h"

#include "Ecs/Registry.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Systems/ParticleSystem.h"

#include <doctest/doctest.h>

namespace
{
	using namespace DirectX;

	constexpr float frameTime = 1.0f / 60.0f;

	ParticleEffectDescription MakeEffect(bool looping, float rate = 100.0f, float lifetime = 1.0f)
	{
		ParticleEffectDescription effect;

		ParticleEmitterDescription& description = effect.emitters.emplace_back().description;
		description.maxParticles = 10000;
		description.rate = rate;
		description.lifetime = { lifetime, lifetime };
		description.speed = { 0.0f, 0.0f };
		description.duration = 0.5f;
		description.looping = looping;

		return effect;
	}

	// a camera at the origin which looks along z, or away from it
	ParticleView MakeView(bool turnedAway = false)
	{
		const XMMATRIX view = XMMatrixLookToLH(XMVectorZero(), XMVectorSet(0.0f, 0.0f, turnedAway ? -1.0f : 1.0f, 0.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));

		ParticleView result;
		result.frustum.Update(view * XMMatrixPerspectiveFovLH(XM_PIDIV2, 1.0f, 0.1f, 1000.0f));

		return result;
	}

	// updates the transforms and then the particles, as Scene::Update does with a GPU
	std::vector<Entity> Run(TestApplication& application, float time, const ParticleView& view = MakeView())
	{
		std::vector<Entity> finished;

		for (int i = 0; i < static_cast<int>(time / frameTime + 0.5f); i++)
		{
			application.Step(frameTime);
			application.scene.GetParticleSystem().Update(application.scene.GetRegistry(), frameTime, view, finished);
		}

		return finished;
	}

	ParticleEffectComponent& GetEffect(TestApplication& application, Entity entity)
	{
		return application.scene.GetRegistry().Get<ParticleEffectComponent>(entity);
	}
}

TEST_SUITE("ParticleScene")
{
	TEST_CASE("A headless scene keeps the component and does nothing")
	{
		TestApplication application;

		const Entity entity = application.CreateEntityAt("Effect", { 0.0f, 0.0f, 5.0f });
		application.scene.AddParticleEffect(entity, MakeEffect(true));
		const Entity oneShot = application.scene.SpawnParticleEffect(MakeEffect(false), { 1.0f, 2.0f, 3.0f });

		for (int i = 0; i < 200; i++)
			application.Step(frameTime);

		CHECK(GetEffect(application, entity).emitters.empty());
		CHECK(application.scene.GetParticleSystem().GetParticleCount() == 0);
		CHECK(application.scene.IsAlive(oneShot));

		application.scene.DestroyEntity(entity);
		application.Step(frameTime);

		CHECK(application.scene.GetParticleSystem().GetDetachedCount() == 0);
	}

	TEST_CASE("An effect follows its entity")
	{
		TestApplication application;

		const Entity entity = application.CreateEntityAt("Effect", { 0.0f, 0.0f, 5.0f });
		ParticleEffectDescription description = MakeEffect(true);
		description.emitters.front().offset = { 1.0f, 0.0f, 0.0f };
		application.scene.AddParticleEffect(entity, description);

		Run(application, 0.2f);

		const ParticleEmitterInstance& instance = GetEffect(application, entity).emitters.front();
		CHECK(instance.emitter->Get(ParticleAttribute::PositionX)[0] == doctest::Approx(1.0f));
		CHECK(application.scene.GetParticleSystem().GetVisibleEmitters().size() == 1);

		// after a teleport nothing is spread over the way
		application.GetTransform(entity).SetPosition({ 0.0f, 3.0f, 5.0f });
		GetEffect(application, entity).Teleport();
		Run(application, frameTime);

		const std::span<const float> heights = instance.emitter->Get(ParticleAttribute::PositionY);

		for (const float y : heights)
			CHECK((y == doctest::Approx(0.0f) || y == doctest::Approx(3.0f)));
	}

	TEST_CASE("Particles of a destroyed entity live on")
	{
		TestApplication application;

		const Entity entity = application.CreateEntityAt("Effect", { 0.0f, 0.0f, 5.0f });
		application.scene.AddParticleEffect(entity, MakeEffect(true));

		Run(application, 0.5f);

		ParticleSystem& system = application.scene.GetParticleSystem();
		const std::uint32_t count = system.GetParticleCount();
		CHECK(count > 40);

		application.scene.DestroyEntity(entity);
		Run(application, 0.2f);

		CHECK_FALSE(application.scene.GetRegistry().IsValid(entity));
		CHECK(system.GetDetachedCount() == 1);
		CHECK(system.GetParticleCount() == count); // none are born, none are old enough to die
		CHECK(system.GetVisibleEmitters().size() == 1);

		Run(application, 1.0f);

		CHECK(system.GetDetachedCount() == 0);
		CHECK(system.GetParticleCount() == 0);
		CHECK(system.GetVisibleEmitters().empty());
	}

	TEST_CASE("A one-shot effect of its own entity finishes")
	{
		TestApplication application;

		const Entity entity = application.scene.SpawnParticleEffect(MakeEffect(false), { 0.0f, 0.0f, 5.0f });

		CHECK(Run(application, 1.0f).empty());

		const std::vector<Entity> finished = Run(application, 1.0f);
		REQUIRE_FALSE(finished.empty());
		CHECK(finished.front() == entity);
	}

	TEST_CASE("Stop, play and restart")
	{
		TestApplication application;

		const Entity entity = application.CreateEntityAt("Effect", { 0.0f, 0.0f, 5.0f });
		application.scene.AddParticleEffect(entity, MakeEffect(true));
		ParticleSystem& system = application.scene.GetParticleSystem();

		GetEffect(application, entity).playing = false;
		Run(application, 0.5f);
		CHECK(system.GetParticleCount() == 0);

		GetEffect(application, entity).playing = true;
		Run(application, 0.5f);
		const std::uint32_t count = system.GetParticleCount();
		CHECK(count > 40);

		GetEffect(application, entity).Restart();
		Run(application, frameTime);
		CHECK(system.GetParticleCount() < 5);

		// a changed description keeps the particles
		Run(application, 0.5f);
		GetEffect(application, entity).description.emitters.front().description.rate = 0.0f;
		GetEffect(application, entity).MarkChanged();
		const std::uint32_t before = system.GetParticleCount();
		Run(application, 0.1f);
		CHECK(system.GetParticleCount() == before);
	}

	TEST_CASE("Looping emitters pause off screen, one-shot ones keep running")
	{
		TestApplication application;

		const Entity looping = application.CreateEntityAt("Looping", { 0.0f, 0.0f, 5.0f });
		application.scene.AddParticleEffect(looping, MakeEffect(true, 100.0f, 100.0f));

		ParticleEffectDescription once = MakeEffect(false, 100.0f, 100.0f);
		once.emitters.front().description.duration = 50.0f;
		const Entity oneShot = application.CreateEntityAt("Once", { 0.0f, 0.0f, 5.0f });
		application.scene.AddParticleEffect(oneShot, once);

		Run(application, 0.5f);
		Run(application, 2.0f, MakeView(true));

		ParticleSystem& system = application.scene.GetParticleSystem();
		CHECK(system.GetVisibleEmitters().empty());
		CHECK(GetEffect(application, looping).emitters.front().isPaused);
		CHECK_FALSE(GetEffect(application, oneShot).emitters.front().isPaused);

		const std::uint32_t paused = GetEffect(application, looping).GetParticleCount();
		CHECK(paused < 160);
		CHECK(GetEffect(application, oneShot).GetParticleCount() > 240);

		// it goes on from where it was, without a jump
		Run(application, 0.1f);
		CHECK_FALSE(GetEffect(application, looping).emitters.front().isPaused);
		CHECK(GetEffect(application, looping).GetParticleCount() <= paused + 11);
	}

	TEST_CASE("Far effects shrink first at the limit of the scene")
	{
		TestApplication application;

		const Entity nearEffect = application.CreateEntityAt("Near", { 0.0f, 0.0f, 5.0f });
		const Entity farEffect = application.CreateEntityAt("Far", { 0.0f, 0.0f, 50.0f });
		application.scene.AddParticleEffect(farEffect, MakeEffect(true, 1000.0f));
		application.scene.AddParticleEffect(nearEffect, MakeEffect(true, 1000.0f));

		ParticleSystem& system = application.scene.GetParticleSystem();
		system.SetMaxParticles(1200);
		Run(application, 2.0f);

		CHECK(system.GetParticleCount() <= 1200);
		CHECK(GetEffect(application, nearEffect).GetParticleCount() > 950);
		CHECK(GetEffect(application, farEffect).GetParticleCount() < 250);
	}

	TEST_CASE("Distance reduces the particles")
	{
		TestApplication application;

		ParticleEffectDescription description = MakeEffect(true, 1000.0f);
		description.emitters.front().description.lodStartDistance = 10.0f;
		description.emitters.front().description.lodEndDistance = 30.0f;

		const Entity entity = application.CreateEntityAt("Effect", { 0.0f, 0.0f, 20.0f });
		application.scene.AddParticleEffect(entity, description);
		Run(application, 2.0f);

		CHECK(GetEffect(application, entity).GetParticleCount() == doctest::Approx(500).epsilon(0.05));
	}
}
