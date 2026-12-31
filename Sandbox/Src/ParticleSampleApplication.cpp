#include "ParticleSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Macros/ErrorMacros.h"

#include <imgui.h>

#include <charconv>
#include <cstdio>
#include <cstring>

namespace
{
	const DirectX::XMFLOAT3 campfirePosition = { -5.0f, 0.0f, 5.0f };
	const DirectX::XMFLOAT3 explosionPosition = { 6.5f, 0.0f, 9.0f };
	const DirectX::XMFLOAT3 sparksPosition = { 0.5f, 1.5f, 7.0f }; // of the nozzle

	const DirectX::XMFLOAT3 fireLightColor = { 5.0f, 2.3f, 0.7f };
	const DirectX::XMFLOAT3 flashLightColor = { 70.0f, 38.0f, 14.0f };

	constexpr float explosionInterval = 3.5f;
	constexpr float flashDuration = 0.8f;

	// the rain falls from above the camera, around a point ahead of it
	constexpr float rainHeight = 8.0f;
	// drops right in front of the camera would be wide streaks over the whole picture
	constexpr float rainAhead = 14.0f;

	constexpr float reportWarmUp = 3.0f;
	constexpr float targetFrameTime = 1000.0f / 144.0f; // in ms

	std::vector<std::string_view> SplitArguments(std::string_view commandLine)
	{
		std::vector<std::string_view> arguments;

		for (size_t begin = commandLine.find_first_not_of(' '); begin != std::string_view::npos; begin = commandLine.find_first_not_of(' ', begin))
		{
			const size_t end = (std::min)(commandLine.find(' ', begin), commandLine.size());

			arguments.push_back(commandLine.substr(begin, end - begin));
			begin = end;
		}

		return arguments;
	}

	ParticleCurve Curve(std::initializer_list<ParticleCurve::Key> keys)
	{
		ParticleCurve curve;

		for (const ParticleCurve::Key& key : keys)
			curve.Add(key.time, key.value);

		return curve;
	}

	ParticleGradient Gradient(std::initializer_list<ParticleGradient::Key> keys)
	{
		ParticleGradient gradient;

		for (const ParticleGradient::Key& key : keys)
			gradient.Add(key.time, key.color);

		return gradient;
	}

	// the ragged puff of the engine, whose frames play once during the life
	void UsePuff(ParticleEmitterDescription& description)
	{
		description.render.texturePath = particleSmokeTexture;
		description.flipbook.columns = 4;
		description.flipbook.rows = 4;
		description.rotation = { 0.0f, DirectX::XM_2PI };
	}

	ParticlePlane Floor(float height)
	{
		return { { 0.0f, 1.0f, 0.0f }, height };
	}

	// one burst, then the effect is over
	ParticleEmitterDescription Burst(std::uint32_t count, ParticleRange lifetime, ParticleRange speed, ParticleRange size)
	{
		ParticleEmitterDescription description;
		description.maxParticles = count;
		description.rate = 0.0f;
		description.bursts = { { 0.0f, count } };
		description.duration = 0.1f;
		description.looping = false;
		description.lifetime = lifetime;
		description.speed = speed;
		description.size = size;

		return description;
	}

	ParticleEmitterDescription Stream(std::uint32_t maxParticles, float rate, ParticleRange lifetime, ParticleRange speed, ParticleRange size)
	{
		ParticleEmitterDescription description;
		description.maxParticles = maxParticles;
		description.rate = rate;
		description.lifetime = lifetime;
		description.speed = speed;
		description.size = size;

		return description;
	}

	// flames are thin and additive, so that they stay orange and only the middle gets bright
	ParticleEffectDescription CreateFlames()
	{
		ParticleEffectDescription effect;

		// outer flames, which lick upwards
		{
			ParticleEmitterDescription flames = Stream(250, 90.0f, { 0.6f, 1.15f }, { 0.6f, 1.2f }, { 0.38f, 0.65f });
			flames.shape.type = ParticleShapeType::Cone;
			flames.shape.radius = 0.32f;
			flames.shape.angle = 0.05f;
			flames.forces.acceleration = { 0.0f, 2.0f, 0.0f };
			flames.forces.noiseStrength = 2.2f;
			flames.forces.noiseFrequency = 2.5f;
			flames.forces.noiseSpeed = 3.0f;
			flames.sizeOverLife = Curve({ { 0.0f, 0.7f }, { 0.25f, 1.0f }, { 1.0f, 0.15f } });
			flames.alphaOverLife = Curve({ { 0.0f, 0.0f }, { 0.15f, 1.0f }, { 0.6f, 0.6f }, { 1.0f, 0.0f } });
			flames.colorOverLife = Gradient({ { 0.0f, { 1.0f, 0.55f, 0.12f, 1.0f } }, { 0.45f, { 1.0f, 0.3f, 0.04f, 1.0f } }, { 1.0f, { 0.6f, 0.08f, 0.01f, 1.0f } } });
			flames.color = { { 1.0f, 1.0f, 1.0f, 0.55f }, { 1.0f, 1.0f, 1.0f, 0.8f } };
			flames.render.blend = ParticleBlendMode::Additive;
			flames.render.softnessDistance = 0.15f;
			// drawn out along the movement, like tongues
			flames.render.mode = ParticleRenderMode::StretchedBillboard;
			flames.render.stretchPerSpeed = 0.22f;
			UsePuff(flames);

			effect.emitters.push_back({ flames, { 0.0f, 0.3f, 0.0f } });
		}

		// hot core
		{
			ParticleEmitterDescription core = Stream(60, 30.0f, { 0.35f, 0.6f }, { 0.2f, 0.5f }, { 0.28f, 0.42f });
			core.shape.type = ParticleShapeType::Circle;
			core.shape.radius = 0.16f;
			core.forces.acceleration = { 0.0f, 1.2f, 0.0f };
			core.sizeOverLife = Curve({ { 0.0f, 1.0f }, { 1.0f, 0.3f } });
			core.alphaOverLife = Curve({ { 0.0f, 0.0f }, { 0.2f, 1.0f }, { 1.0f, 0.0f } });
			core.color = { { 1.0f, 0.6f, 0.15f, 0.3f }, { 1.0f, 0.7f, 0.22f, 0.4f } };
			core.render.blend = ParticleBlendMode::Additive;
			core.render.softnessDistance = 0.15f;
			UsePuff(core);

			// upright, so that its velocity is up as well
			core.shape.type = ParticleShapeType::Cone;
			core.shape.angle = 0.0f;

			effect.emitters.push_back({ core, { 0.0f, 0.28f, 0.0f } });
		}

		// smoke
		{
			ParticleEmitterDescription smoke = Stream(120, 14.0f, { 4.0f, 6.0f }, { 0.5f, 0.8f }, { 1.6f, 2.4f });
			smoke.shape.type = ParticleShapeType::Cone;
			smoke.shape.radius = 0.2f;
			smoke.shape.angle = 0.15f;
			smoke.forces.acceleration = { 0.0f, 0.3f, 0.0f };
			smoke.forces.wind = { 0.7f, 0.0f, 0.15f };
			smoke.forces.drag = 0.35f;
			smoke.forces.noiseStrength = 0.35f;
			smoke.forces.noiseFrequency = 0.8f;
			smoke.sizeOverLife = Curve({ { 0.0f, 0.3f }, { 1.0f, 1.3f } });
			smoke.alphaOverLife = Curve({ { 0.0f, 0.0f }, { 0.2f, 1.0f }, { 0.6f, 0.6f }, { 1.0f, 0.0f } });
			smoke.angularSpeed = { -0.4f, 0.4f };
			smoke.color = { { 0.55f, 0.53f, 0.52f, 0.3f }, { 0.7f, 0.68f, 0.66f, 0.42f } };
			smoke.render.lit = true;
			smoke.render.intensity = 1.1f;
			smoke.render.softnessDistance = 0.8f;
			UsePuff(smoke);

			// above the light of the fire, which would make it glow
			effect.emitters.push_back({ smoke, { 0.0f, 1.75f, 0.0f } });
		}

		// embers
		{
			ParticleEmitterDescription embers = Stream(120, 22.0f, { 1.2f, 3.0f }, { 0.7f, 1.8f }, { 0.025f, 0.05f });
			embers.shape.type = ParticleShapeType::Cone;
			embers.shape.radius = 0.25f;
			embers.shape.angle = 0.45f;
			embers.forces.acceleration = { 0.0f, 0.4f, 0.0f };
			embers.forces.drag = 0.4f;
			embers.forces.wind = { 0.5f, 0.0f, 0.1f };
			embers.forces.noiseStrength = 3.0f;
			embers.forces.noiseFrequency = 1.5f;
			embers.forces.noiseSpeed = 2.0f;
			embers.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 0.7f, 0.8f }, { 1.0f, 0.0f } });
			embers.colorOverLife = Gradient({ { 0.0f, { 1.0f, 0.75f, 0.3f, 1.0f } }, { 1.0f, { 1.0f, 0.25f, 0.03f, 1.0f } } });
			embers.render.blend = ParticleBlendMode::Additive;

			effect.emitters.push_back({ embers, { 0.0f, 0.5f, 0.0f } });
		}

		return effect;
	}

	ParticleEffectDescription CreateExplosion(std::uint32_t seed)
	{
		ParticleEffectDescription effect;

		// flash
		{
			ParticleEmitterDescription flash = Burst(3, { 0.15f, 0.25f }, { 0.0f, 0.0f }, { 6.0f, 8.0f });
			flash.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 1.0f, 0.0f } });
			flash.color = { { 1.0f, 0.8f, 0.45f, 0.8f }, { 1.0f, 0.85f, 0.55f, 0.9f } };
			flash.render.blend = ParticleBlendMode::Additive;
			flash.render.softnessDistance = 2.0f;

			effect.emitters.push_back({ flash, { 0.0f, 1.0f, 0.0f } });
		}

		// smoke, below the fire in the order of emitters, both are sorted by distance anyway
		{
			ParticleEmitterDescription smoke = Burst(80, { 2.0f, 3.2f }, { 1.0f, 4.5f }, { 1.6f, 2.7f });
			smoke.shape.type = ParticleShapeType::Hemisphere;
			smoke.shape.radius = 0.6f;
			smoke.forces.drag = 2.2f;
			smoke.forces.acceleration = { 0.0f, 0.9f, 0.0f };
			smoke.forces.noiseStrength = 0.6f;
			smoke.sizeOverLife = Curve({ { 0.0f, 0.5f }, { 0.3f, 1.0f }, { 1.0f, 1.4f } });
			smoke.alphaOverLife = Curve({ { 0.0f, 0.0f }, { 0.12f, 1.0f }, { 0.5f, 0.7f }, { 1.0f, 0.0f } });
			smoke.angularSpeed = { -0.6f, 0.6f };
			smoke.color = { { 0.45f, 0.42f, 0.4f, 0.5f }, { 0.8f, 0.72f, 0.66f, 0.65f } };
			smoke.render.lit = true;
			smoke.render.intensity = 2.0f;
			smoke.render.softnessDistance = 0.8f;
			UsePuff(smoke);

			effect.emitters.push_back({ smoke, { 0.0f, 0.7f, 0.0f } });
		}

		// fire ball
		{
			ParticleEmitterDescription fire = Burst(130, { 0.45f, 1.1f }, { 1.0f, 10.0f }, { 1.1f, 2.1f });
			fire.shape.type = ParticleShapeType::Hemisphere;
			fire.shape.radius = 0.4f;
			fire.forces.drag = 5.0f;
			fire.forces.acceleration = { 0.0f, 1.5f, 0.0f };
			fire.sizeOverLife = Curve({ { 0.0f, 0.5f }, { 0.3f, 1.0f }, { 1.0f, 0.7f } });
			fire.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 0.5f, 0.6f }, { 1.0f, 0.0f } });
			fire.colorOverLife = Gradient({ { 0.0f, { 1.0f, 0.65f, 0.2f, 1.0f } }, { 0.4f, { 1.0f, 0.32f, 0.05f, 1.0f } }, { 1.0f, { 0.45f, 0.07f, 0.02f, 1.0f } } });
			fire.color = { { 1.0f, 1.0f, 1.0f, 0.6f }, { 1.0f, 1.0f, 1.0f, 0.85f } };
			fire.render.blend = ParticleBlendMode::Additive;
			fire.render.softnessDistance = 0.5f;
			UsePuff(fire);

			effect.emitters.push_back({ fire, { 0.0f, 0.7f, 0.0f } });
		}

		// debris
		{
			ParticleEmitterDescription debris = Burst(40, { 1.6f, 2.8f }, { 4.0f, 10.0f }, { 0.07f, 0.2f });
			debris.shape.type = ParticleShapeType::Cone;
			debris.shape.radius = 0.4f;
			debris.shape.angle = 1.0f;
			debris.forces.gravityFactor = 1.0f;
			debris.rotation = { 0.0f, DirectX::XM_2PI };
			debris.angularSpeed = { -10.0f, 10.0f };
			debris.sizeOverLife = Curve({ { 0.0f, 1.0f }, { 0.8f, 1.0f }, { 1.0f, 0.0f } });
			debris.color = { { 0.22f, 0.17f, 0.13f, 1.0f }, { 0.55f, 0.45f, 0.35f, 1.0f } };
			debris.render.mode = ParticleRenderMode::Mesh;
			debris.render.lit = true;
			debris.collision.planes = { Floor(0.0f) };
			debris.collision.bounce = 0.35f;
			debris.collision.friction = 0.35f;

			effect.emitters.push_back({ debris, { 0.0f, 0.3f, 0.0f } });
		}

		// burning pieces, which draw trails
		{
			ParticleEmitterDescription streaks = Burst(22, { 0.8f, 1.5f }, { 6.0f, 11.0f }, { 0.07f, 0.11f });
			streaks.shape.type = ParticleShapeType::Cone;
			streaks.shape.radius = 0.2f;
			streaks.shape.angle = 1.1f;
			streaks.forces.gravityFactor = 0.9f;
			streaks.forces.drag = 0.5f;
			streaks.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 0.7f, 0.8f }, { 1.0f, 0.0f } });
			streaks.colorOverLife = Gradient({ { 0.0f, { 1.0f, 0.75f, 0.35f, 1.0f } }, { 1.0f, { 0.9f, 0.2f, 0.03f, 1.0f } } });
			streaks.render.mode = ParticleRenderMode::Trail;
			streaks.render.blend = ParticleBlendMode::Additive;
			streaks.render.trailSegments = 20;
			streaks.render.trailDuration = 0.3f;
			streaks.render.trailWidth = Curve({ { 0.0f, 1.0f }, { 1.0f, 0.0f } });
			streaks.collision.planes = { Floor(0.0f) };
			streaks.collision.bounce = 0.3f;
			streaks.collision.friction = 0.3f;

			effect.emitters.push_back({ streaks, { 0.0f, 0.4f, 0.0f } });
		}

		// every explosion looks a little different
		for (size_t i = 0; i < effect.emitters.size(); i++)
			effect.emitters[i].description.seed = seed * 16 + static_cast<std::uint32_t>(i);

		return effect;
	}

	ParticleEffectDescription CreateSparkShower()
	{
		ParticleEmitterDescription sparks = Stream(1500, 420.0f, { 0.8f, 2.2f }, { 3.0f, 6.5f }, { 0.018f, 0.032f });
		sparks.shape.type = ParticleShapeType::Cone;
		sparks.shape.radius = 0.03f;
		sparks.shape.angle = 0.38f;
		sparks.forces.gravityFactor = 1.0f;
		sparks.forces.drag = 0.25f;
		sparks.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 0.6f, 0.9f }, { 1.0f, 0.0f } });
		sparks.colorOverLife = Gradient({ { 0.0f, { 1.0f, 0.85f, 0.45f, 1.0f } }, { 0.35f, { 1.0f, 0.55f, 0.12f, 1.0f } }, { 1.0f, { 0.85f, 0.18f, 0.02f, 1.0f } } });
		sparks.render.mode = ParticleRenderMode::StretchedBillboard;
		sparks.render.blend = ParticleBlendMode::Additive;
		sparks.render.stretchPerSpeed = 0.035f;
		// the floor plate
		sparks.collision.planes = { Floor(0.06f) };
		sparks.collision.bounce = 0.65f;
		sparks.collision.friction = 0.2f;
		sparks.collision.lifetimeLoss = 0.05f;

		ParticleEmitterDescription glow = Stream(20, 30.0f, { 0.08f, 0.14f }, { 0.0f, 0.0f }, { 0.25f, 0.45f });
		glow.color = { { 1.0f, 0.6f, 0.2f, 0.4f }, { 1.0f, 0.75f, 0.35f, 0.6f } };
		glow.render.blend = ParticleBlendMode::Additive;
		glow.render.softnessDistance = 0.2f;

		ParticleEffectDescription effect;
		effect.emitters.push_back({ sparks });
		effect.emitters.push_back({ glow });

		return effect;
	}

	ParticleEffectDescription CreateRainDrops()
	{
		ParticleEmitterDescription rain = Stream(9000, 9000.0f, { 1.6f, 1.6f }, { -15.0f, -12.0f }, { 0.012f, 0.018f });
		rain.shape.type = ParticleShapeType::Box;
		rain.shape.halfExtents = { 14.0f, 1.0f, 12.0f };
		rain.color = { { 0.5f, 0.62f, 0.82f, 0.25f }, { 0.65f, 0.75f, 0.95f, 0.45f } };
		rain.render.mode = ParticleRenderMode::StretchedBillboard;
		rain.render.stretchPerSpeed = 0.035f;
		rain.collision.planes = { Floor(0.0f) };
		rain.collision.kill = true;

		ParticleEffectDescription effect;
		effect.emitters.push_back({ rain });

		return effect;
	}

	// drops thrown up at random points of the floor
	ParticleEffectDescription CreateSplashes()
	{
		ParticleEmitterDescription splashes = Stream(1200, 3500.0f, { 0.12f, 0.24f }, { 0.5f, 1.4f }, { 0.04f, 0.075f });
		splashes.shape.type = ParticleShapeType::Box;
		splashes.shape.halfExtents = { 12.0f, 0.0f, 12.0f };
		splashes.forces.gravityFactor = 0.8f;
		splashes.alphaOverLife = Curve({ { 0.0f, 1.0f }, { 1.0f, 0.0f } });
		splashes.color = { { 0.6f, 0.72f, 0.92f, 0.6f }, { 0.75f, 0.85f, 1.0f, 0.85f } };
		splashes.seed = 7;

		ParticleEffectDescription effect;
		effect.emitters.push_back({ splashes });

		return effect;
	}

	// 100,000 drifting motes in four colors, half of them alpha blended so that they have to be sorted
	ParticleEffectDescription CreateSwarm()
	{
		constexpr DirectX::XMFLOAT4 colors[] = { { 0.3f, 0.75f, 1.0f, 0.55f }, { 1.0f, 0.6f, 0.2f, 0.55f }, { 0.55f, 1.0f, 0.45f, 0.55f }, { 0.85f, 0.45f, 1.0f, 0.55f } };

		constexpr std::uint32_t perEmitter = 25000;
		constexpr float lifetime = 2.5f;

		ParticleEffectDescription effect;

		for (std::uint32_t i = 0; i < 4; i++)
		{
			ParticleEmitterDescription motes = Stream(perEmitter + 500, static_cast<float>(perEmitter) / lifetime, { lifetime, lifetime }, { 0.1f, 0.5f }, { 0.025f, 0.055f });
			motes.shape.type = ParticleShapeType::Box;
			motes.shape.halfExtents = { 6.0f, 2.2f, 4.0f };
			motes.forces.noiseStrength = 2.0f;
			motes.forces.noiseFrequency = 0.6f;
			motes.forces.drag = 0.6f;
			motes.alphaOverLife = Curve({ { 0.0f, 0.0f }, { 0.2f, 1.0f }, { 0.8f, 1.0f }, { 1.0f, 0.0f } });
			motes.color = { colors[i], colors[i] };
			motes.render.blend = i % 2 == 0 ? ParticleBlendMode::Additive : ParticleBlendMode::Alpha;
			motes.seed = 100 + i;

			effect.emitters.push_back({ motes, { i % 2 == 0 ? -3.0f : 3.0f, i < 2 ? 0.0f : 0.8f, 0.0f } });
		}

		return effect;
	}
}

ParticleSampleApplication::ParticleSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine)
	:
	Application(width, height, name)
{
	const std::vector<std::string_view> arguments = SplitArguments(commandLine);

	for (size_t i = 0; i < arguments.size(); i++)
	{
		const std::string_view value = i + 1 < arguments.size() ? arguments[i + 1] : std::string_view();

		if (arguments[i] == "-stress")
			m_startsStressed = true;
		else if (arguments[i] == "-station")
		{
			constexpr std::string_view names[] = { "all", "campfire", "explosion", "sparks", "rain" };
			const auto found = std::ranges::find(names, value);

			THROW_INTERNAL_ERROR_IF("\"-station\" needs one of all, campfire, explosion, sparks, rain", found == std::end(names));

			m_station = static_cast<Station>(found - std::begin(names));
		}
		else if (arguments[i] == "-report")
		{
			const std::from_chars_result result = std::from_chars(value.data(), value.data() + value.size(), m_reportDuration);

			THROW_INTERNAL_ERROR_IF("\"-report\" needs a number of seconds", result.ec != std::errc{} || !(m_reportDuration > 0.0f));
		}
	}

	// a single station is looked at without the rain, the panel turns it on again
	m_isRainOn = m_station == Station::All || m_station == Station::Rain;
}

void ParticleSampleApplication::InitializeScene()
{
	// position and pitch, yaw of each station
	struct View
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 rotation;
	};

	const View views[] =
	{
		{ { 0.5f, 4.0f, -3.0f }, { 0.27f, 0.0f, 0.0f } },
		{ { campfirePosition.x + 0.6f, 2.0f, campfirePosition.z - 4.2f }, { 0.08f, -0.1f, 0.0f } },
		{ { explosionPosition.x - 0.3f, 2.6f, explosionPosition.z - 6.5f }, { 0.1f, 0.05f, 0.0f } },
		{ { sparksPosition.x + 0.8f, 2.3f, sparksPosition.z - 5.0f }, { 0.22f, -0.05f, 0.0f } },
		{ { 0.0f, 2.6f, -4.0f }, { 0.12f, 0.0f, 0.0f } }
	};

	const View& view = views[static_cast<size_t>(m_station)];

	m_camera = EntityFactory::CreateCamera(graphics, scene, view.position, view.rotation);

	// a moonlit night. The sun has to be created before the moon
	{
		const Entity sun = EntityFactory::CreateDirectionalLight(scene, { 1.0f, 0.0f, 0.0f });
		const Entity moon = EntityFactory::CreateDirectionalLight(scene, { -1.0f, 0.0f, 0.0f });

		DayNightSettings& settings = m_cycle.GetSettings();
		settings.hour = 23.0f;
		settings.paused = true;
		settings.sunTilt = -DirectX::XM_PI / 5.0f;
		settings.moonLight = { 0.3f, 0.4f, 0.7f };
		settings.ambientSky = { { 0.0f, { 0.11f, 0.14f, 0.23f } } };
		settings.ambientGround = { { 0.0f, { 0.05f, 0.055f, 0.08f } } };
		settings.fog = { { 0.0f, { 0.03f, 0.045f, 0.08f } } };

		m_cycle.Update(scene, sun, moon, 0.0f);

		SceneEnvironment& environment = scene.GetEnvironment();
		environment.sky.mode = SkyMode::Gradient;
		environment.fog.enabled = true;
		environment.fog.density = 0.025f;
		environment.fog.startDistance = 12.0f;
		environment.fog.heightFalloff = 0.1f;
	}

	// tone mapped, with a glow around what is bright
	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Aces;
		postProcess.exposure = 0.6f; // the curve darkens the middle tones
		postProcess.bloom.enabled = true;
		postProcess.bloom.threshold = 0.9f;
		postProcess.bloom.intensity = 0.3f;
		postProcess.bloom.scatter = 0.8f;
	}

	CreateGround();
	CreateCampfire();
	CreateExplosionSite();
	CreateSparks();
	CreateRain();

	SetStress(m_startsStressed);
}

void ParticleSampleApplication::CreateGround()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness = 0.0f)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("particleGround", { 0.2f, 0.23f, 0.17f }, 0.95f);
	add("particleStone", { 0.42f, 0.42f, 0.44f }, 0.85f);
	add("particleWood", { 0.3f, 0.17f, 0.08f }, 0.9f);
	add("particleMetal", { 0.25f, 0.27f, 0.3f }, 0.7f, 0.3f);
	add("particleScorched", { 0.14f, 0.11f, 0.085f }, 0.95f);

	// its top is the floor at height 0
	EntityFactory::CreateCube(graphics, scene, "particleGround", { 120.0f, 1.0f, 120.0f }, { 0.0f, -0.5f, 30.0f });

	// standing stones, which give depth to the night
	for (int i = 0; i < 9; i++)
	{
		const float height = 2.0f + static_cast<float>((i * 7) % 4);
		const float x = -20.0f + 5.0f * static_cast<float>(i);
		const float z = 20.0f + static_cast<float>((i * 5) % 7);

		EntityFactory::CreateCube(graphics, scene, "particleStone", { 1.1f, height, 1.1f }, { x, height * 0.5f, z });
	}
}

void ParticleSampleApplication::CreateCampfire()
{
	const DirectX::XMFLOAT3 center = campfirePosition;

	// ring of stones
	for (int i = 0; i < 10; i++)
	{
		const float angle = DirectX::XM_2PI * static_cast<float>(i) / 10.0f;

		EntityFactory::CreateSphere(graphics, scene, "particleStone", 0.28f + 0.05f * static_cast<float>(i % 3),
			{ center.x + 0.75f * std::cos(angle), 0.08f, center.z + 0.75f * std::sin(angle) });
	}

	// logs which lean together
	for (int i = 0; i < 5; i++)
	{
		const float angle = DirectX::XM_2PI * static_cast<float>(i) / 5.0f;

		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(1.15f, -angle - DirectX::XM_PIDIV2, 0.0f));

		EntityFactory::CreateCube(graphics, scene, "particleWood", { 0.14f, 0.14f, 0.85f },
			{ center.x + 0.25f * std::cos(angle), 0.22f, center.z + 0.25f * std::sin(angle) }, rotation);
	}

	// seats
	EntityFactory::CreateCube(graphics, scene, "particleWood", { 0.4f, 0.4f, 1.8f }, { center.x - 2.0f, 0.2f, center.z + 0.2f });
	EntityFactory::CreateCube(graphics, scene, "particleWood", { 1.8f, 0.4f, 0.4f }, { center.x + 0.2f, 0.2f, center.z + 2.1f });

	m_flames = AddEffect("Campfire", CreateFlames(), center);
	m_fireLight = AddLight("Campfire light", { center.x, 0.95f, center.z }, 14.0f, true);
}

void ParticleSampleApplication::CreateExplosionSite()
{
	const DirectX::XMFLOAT3 center = explosionPosition;

	EntityFactory::CreateCube(graphics, scene, "particleScorched", { 3.0f, 0.04f, 3.0f }, { center.x, 0.0f, center.z });

	EntityFactory::CreateCube(graphics, scene, "particleStone", { 1.0f, 1.0f, 1.0f }, { center.x + 2.6f, 0.5f, center.z + 1.0f });
	EntityFactory::CreateCube(graphics, scene, "particleStone", { 0.7f, 1.8f, 0.7f }, { center.x - 2.7f, 0.9f, center.z + 1.8f });

	// one light for all explosions, dark between them
	m_flashLight = AddLight("Explosion light", { center.x, 1.6f, center.z }, 0.01f, false);
}

void ParticleSampleApplication::CreateSparks()
{
	const DirectX::XMFLOAT3 nozzle = sparksPosition;

	// a plate on the floor, and a post with an arm which the sparks come out of
	EntityFactory::CreateCube(graphics, scene, "particleMetal", { 4.5f, 0.06f, 4.0f }, { nozzle.x + 0.6f, 0.03f, nozzle.z });
	EntityFactory::CreateCube(graphics, scene, "particleMetal", { 0.2f, 1.6f, 0.2f }, { nozzle.x - 0.75f, 0.8f, nozzle.z });
	EntityFactory::CreateCube(graphics, scene, "particleMetal", { 0.7f, 0.14f, 0.14f }, { nozzle.x - 0.4f, nozzle.y, nozzle.z });

	m_sparks = AddEffect("Sparks", CreateSparkShower(), nozzle);

	// the cone of the emitter points up, it is turned to the side
	scene.GetRegistry().Get<TransformComponent>(m_sparks).SetEulerRotation({ 0.0f, 0.0f, -1.75f });

	// where most of them hit the floor
	const Entity light = AddLight("Sparks light", { nozzle.x + 1.8f, 0.9f, nozzle.z }, 4.0f, false);
	scene.GetRegistry().Get<PointLightComponent>(light).color = { 0.8f, 0.4f, 0.12f };
}

void ParticleSampleApplication::CreateRain()
{
	m_rain = AddEffect("Rain", CreateRainDrops(), { 0.0f, rainHeight, 0.0f });
	m_splashes = AddEffect("Rain splashes", CreateSplashes(), { 0.0f, 0.02f, 0.0f });

	UpdateRain();

	SetPlaying(m_rain, m_isRainOn);
	SetPlaying(m_splashes, m_isRainOn);
}

void ParticleSampleApplication::SetStress(bool enabled)
{
	if (enabled == scene.IsAlive(m_stress))
		return;

	if (enabled)
		m_stress = AddEffect("Swarm", CreateSwarm(), { 0.0f, 4.0f, 10.0f });
	else
		scene.DestroyEntity(m_stress);
}

Entity ParticleSampleApplication::AddEffect(const char* name, ParticleEffectDescription description, DirectX::XMFLOAT3 position)
{
	const Entity entity = scene.CreateEntity(name);

	scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);
	scene.AddParticleEffect(entity, std::move(description));

	return entity;
}

Entity ParticleSampleApplication::AddLight(const char* name, DirectX::XMFLOAT3 position, float range, bool castsShadows)
{
	const Entity entity = scene.CreateEntity(name);

	scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

	PointLightComponent& light = scene.GetRegistry().Add<PointLightComponent>(entity);
	light.color = { 0.0f, 0.0f, 0.0f };
	light.range = range;
	light.castsShadows = castsShadows;

	return entity;
}

void ParticleSampleApplication::OnUpdate(float deltaTime)
{
	m_time += deltaTime;

	if (window.input.GetKeyDown(KEY_B))
		Explode();

	DrawPanel();

	UpdateExplosions(deltaTime);
	UpdateCampfireLight();
	UpdateRain();

	if (m_reportDuration > 0.0f)
		UpdateReport(deltaTime);
}

void ParticleSampleApplication::Explode()
{
	m_explosionCount++;
	m_flashAge = 0.0f;

	// the effect removes its entity when the last particle is gone
	scene.SpawnParticleEffect(CreateExplosion(m_explosionCount), explosionPosition);
}

void ParticleSampleApplication::UpdateExplosions(float deltaTime)
{
	if (m_isExplosionOn)
	{
		m_untilExplosion -= deltaTime;

		if (m_untilExplosion <= 0.0f)
		{
			m_untilExplosion = explosionInterval;
			Explode();
		}
	}

	PointLightComponent& light = scene.GetRegistry().Get<PointLightComponent>(m_flashLight);

	const float rest = (std::max)(0.0f, 1.0f - m_flashAge / flashDuration);
	const float strength = rest * rest;

	light.color = { flashLightColor.x * strength, flashLightColor.y * strength, flashLightColor.z * strength };
	light.range = rest > 0.0f ? 18.0f : 0.01f;

	// after the light was set, so that the frame of the explosion has all of it
	m_flashAge += deltaTime;
}

void ParticleSampleApplication::UpdateCampfireLight()
{
	// sines of unrelated speeds don't repeat soon
	const float flicker = 0.85f + 0.09f * std::sin(m_time * 11.3f) + 0.06f * std::sin(m_time * 23.7f + 1.7f) + 0.05f * std::sin(m_time * 5.1f + 0.4f);
	const float strength = m_isCampfireOn ? flicker : 0.0f;

	scene.GetRegistry().Get<PointLightComponent>(m_fireLight).color = { fireLightColor.x * strength, fireLightColor.y * strength, fireLightColor.z * strength };
}

// the emitters follow the camera, the drops stay where they are in the world
void ParticleSampleApplication::UpdateRain()
{
	Registry& registry = scene.GetRegistry();

	const TransformComponent& camera = registry.Get<TransformComponent>(m_camera);
	const DirectX::XMFLOAT3 position = camera.GetPosition();

	DirectX::XMFLOAT3 forward;
	DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), camera.GetQuaternionRotation()));

	const float length = std::sqrt(forward.x * forward.x + forward.z * forward.z);
	const float ahead = length > 0.001f ? rainAhead / length : 0.0f;
	const float x = position.x + forward.x * ahead;
	const float z = position.z + forward.z * ahead;

	registry.Get<TransformComponent>(m_rain).SetPosition({ x, (std::max)(position.y, 0.0f) + rainHeight, z });
	registry.Get<TransformComponent>(m_splashes).SetPosition({ x, 0.02f, z });
}

void ParticleSampleApplication::SetPlaying(Entity effect, bool playing)
{
	scene.GetRegistry().Get<ParticleEffectComponent>(effect).playing = playing;
}

void ParticleSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(360.0f, 280.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Particle sample"))
	{
		const ParticleSystem& particles = scene.GetParticleSystem();

		ImGui::Text("Particles: %u", particles.GetParticleCount());
		ImGui::Text("Emitters: %u, visible: %zu", particles.GetEmitterCount(), particles.GetVisibleEmitters().size());
		ImGui::Text("Entities: %zu", scene.GetRegistry().Count<TransformComponent>());
		ImGui::Separator();

		if (ImGui::Checkbox("campfire", &m_isCampfireOn))
			SetPlaying(m_flames, m_isCampfireOn);

		ImGui::Checkbox("explosions", &m_isExplosionOn);

		if (ImGui::Checkbox("sparks", &m_areSparksOn))
			SetPlaying(m_sparks, m_areSparksOn);

		if (ImGui::Checkbox("rain", &m_isRainOn))
		{
			SetPlaying(m_rain, m_isRainOn);
			SetPlaying(m_splashes, m_isRainOn);
		}

		ImGui::Separator();

		if (ImGui::Button("explode (B)"))
			Explode();

		ImGui::SameLine();
		ImGui::Text("%u so far", m_explosionCount);

		const bool isStressed = scene.IsAlive(m_stress);

		if (ImGui::Button(isStressed ? "remove the 100,000 particles" : "100,000 particles"))
			SetStress(!isStressed);
	}

	ImGui::End();
}

void ParticleSampleApplication::UpdateReport(float deltaTime)
{
	if (m_isReportDone)
		return;

	m_reportTime += deltaTime;

	if (m_reportTime < reportWarmUp)
		return;

	const float frameTime = deltaTime * 1000.0f;

	m_frameSum += frameTime;
	m_frameMaximum = (std::max)(m_frameMaximum, frameTime);
	m_frameCount++;
	m_particleSum += scene.GetParticleSystem().GetParticleCount();

	// half a refresh too late means that one was missed
	if (frameTime > 1.5f * targetFrameTime)
		m_lateFrames++;

	// the profiler publishes every half second, the first values still contain the warm-up
	if (m_reportTime >= reportWarmUp + 0.5f)
	{
		const CPUProfiler& cpu = graphics.GetProfiler().GetCPUProfiler();

		for (const CPUProfiler::Node& node : cpu.GetNodes())
			AddTiming(node.name, false, node.statistics);

		AddTiming("CPU work", false, cpu.GetWork());

		const GPUProfiler& gpu = graphics.GetProfiler().GetGPUProfiler();

		for (const GPUProfiler::Step& step : gpu.GetSteps())
			AddTiming(step.name, true, step.statistics);

		AddTiming("GPU frame", true, gpu.GetTotal());
	}

	if (m_reportTime >= reportWarmUp + m_reportDuration)
	{
		PrintReport();
		m_isReportDone = true;
	}
}

void ParticleSampleApplication::AddTiming(const char* name, bool isGpu, const StepStatistics& statistics)
{
	auto found = std::ranges::find_if(m_timings, [&](const Timing& timing) { return timing.isGpu == isGpu && std::strcmp(timing.name, name) == 0; });

	if (found == m_timings.end())
		found = m_timings.insert(m_timings.end(), { name, isGpu });

	found->sum += statistics.average;
	found->maximum = (std::max)(found->maximum, statistics.maximum);
	found->samples++;
}

void ParticleSampleApplication::PrintReport() const
{
	std::printf("report: %u frames, frame average %.2f ms, maximum %.2f ms, over %.1f ms: %u, particles %llu, explosions %u, entities %zu\n",
		m_frameCount, m_frameSum / m_frameCount, m_frameMaximum, 1.5f * targetFrameTime, m_lateFrames,
		m_particleSum / m_frameCount, m_explosionCount, scene.GetRegistry().Count<TransformComponent>());

	std::string line;

	for (const bool isGpu : { false, true })
	{
		line = isGpu ? "GPU avg/max:" : "CPU avg/max:";

		for (const Timing& timing : m_timings)
		{
			const double average = timing.sum / timing.samples;

			// small steps would only be noise
			if (timing.isGpu != isGpu || average < 0.1)
				continue;

			char text[96];
			std::snprintf(text, sizeof(text), " %s %.2f/%.2f,", timing.name, average, timing.maximum);
			line += text;
		}

		std::printf("%s\n", line.c_str());
	}

	std::fflush(stdout);
}
