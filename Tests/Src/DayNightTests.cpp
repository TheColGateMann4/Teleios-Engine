// the day and night cycle, without drawing
#include "Scene/Scene.h"
#include "Scene/DayNightCycle.h"

#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

namespace
{
	float Brightness(DirectX::XMFLOAT3 color)
	{
		return std::max({ color.x, color.y, color.z });
	}

	float Difference(DirectX::XMFLOAT3 first, DirectX::XMFLOAT3 second)
	{
		return std::max({ std::abs(first.x - second.x), std::abs(first.y - second.y), std::abs(first.z - second.z) });
	}

	void CheckContinuous(const DayNightState& previous, const DayNightState& next)
	{
		CHECK(Difference(previous.sunDirection, next.sunDirection) < 0.01f);
		CHECK(Difference(previous.moonDirection, next.moonDirection) < 0.01f);
		CHECK(Difference(previous.sunLight, next.sunLight) < 0.2f);
		CHECK(Difference(previous.moonLight, next.moonLight) < 0.05f);
		CHECK(Difference(previous.sunDisc, next.sunDisc) < 0.15f);
		CHECK(Difference(previous.moonDisc, next.moonDisc) < 0.05f);
		CHECK(Difference(previous.ambientSky, next.ambientSky) < 0.02f);
		CHECK(Difference(previous.ambientGround, next.ambientGround) < 0.02f);
		CHECK(Difference(previous.zenith, next.zenith) < 0.02f);
		CHECK(Difference(previous.horizon, next.horizon) < 0.03f);
		CHECK(Difference(previous.ground, next.ground) < 0.02f);
		CHECK(Difference(previous.fog, next.fog) < 0.03f);
		CHECK(std::abs(previous.starAmount - next.starAmount) < 0.05f);
	}

	Entity AddLight(Scene& scene, const char* name)
	{
		const Entity entity = scene.CreateEntity(name);
		scene.GetRegistry().Add<DirectionalLightComponent>(entity);

		return entity;
	}

	DirectX::XMFLOAT3 GetDirection(Scene& scene, Entity entity)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), scene.GetRegistry().Get<TransformComponent>(entity).GetQuaternionRotation()));

		return result;
	}
}

TEST_SUITE("DayNight")
{
	TEST_CASE("The sun is up at noon and the moon at midnight")
	{
		const DayNightCycle cycle;
		const float tilt = cycle.GetSettings().sunTilt;
		const DirectX::XMFLOAT3 down = { 0.0f, -std::cos(tilt), -std::sin(tilt) };

		const DayNightState noon = cycle.Evaluate(12.0f);
		CHECK(Difference(noon.sunDirection, down) < 0.0001f);
		CHECK(Brightness(noon.sunLight) > 1.0f);
		CHECK(Brightness(noon.moonLight) == 0.0f);
		CHECK(noon.starAmount == 0.0f);

		const DayNightState midnight = cycle.Evaluate(0.0f);
		CHECK(Difference(midnight.moonDirection, down) < 0.0001f);
		CHECK(Brightness(midnight.moonLight) > 0.1f);
		CHECK(Brightness(midnight.sunLight) == 0.0f);
		CHECK(Brightness(midnight.sunDisc) == 0.0f);
		CHECK(midnight.starAmount == doctest::Approx(1.0f));

		// sunrise at +X
		CHECK(cycle.Evaluate(6.0f).sunDirection.x == doctest::Approx(-1.0f));
	}

	TEST_CASE("Nothing jumps during a day and never both lights are bright")
	{
		const DayNightCycle cycle;
		DayNightState previous = cycle.Evaluate(0.0f);

		// one more than a day, to cross midnight
		for (unsigned int minute = 1; minute <= 24 * 60 + 1; minute++)
		{
			const DayNightState state = cycle.Evaluate(static_cast<float>(minute) / 60.0f);

			CheckContinuous(previous, state);
			CHECK(std::min(Brightness(state.sunLight), Brightness(state.moonLight)) == 0.0f);

			previous = state;
		}

		// the sun is dark before it sets
		CHECK(Brightness(cycle.Evaluate(18.0f).sunLight) < 0.001f);
		CHECK(Brightness(cycle.Evaluate(18.0f).moonLight) < 0.001f);
	}

	TEST_CASE("Hours wrap around")
	{
		const DayNightCycle cycle;

		CheckContinuous(cycle.Evaluate(23.999f), cycle.Evaluate(0.0f));
		CHECK(Difference(cycle.Evaluate(24.0f).sunDirection, cycle.Evaluate(0.0f).sunDirection) == 0.0f);
		CHECK(Difference(cycle.Evaluate(-1.0f).sunDirection, cycle.Evaluate(23.0f).sunDirection) < 0.0001f);
		CHECK(Difference(cycle.Evaluate(36.0f).zenith, cycle.Evaluate(12.0f).zenith) < 0.0001f);
	}

	TEST_CASE("Update advances the time, unless paused")
	{
		Scene scene;
		const Entity sun = AddLight(scene, "Sun");
		const Entity moon = AddLight(scene, "Moon");

		DayNightSettings settings;
		settings.hour = 23.0f;
		settings.dayLength = 24.0f; // a second is an hour
		DayNightCycle cycle(settings);

		cycle.Update(scene, sun, moon, 2.0f);
		CHECK(cycle.GetSettings().hour == doctest::Approx(1.0f));

		const DayNightState state = cycle.Evaluate(1.0f);
		CHECK(Difference(GetDirection(scene, sun), state.sunDirection) < 0.001f);
		CHECK(Difference(GetDirection(scene, moon), state.moonDirection) < 0.001f);
		CHECK(Difference(scene.GetRegistry().Get<DirectionalLightComponent>(moon).color, state.moonLight) == 0.0f);
		CHECK(Difference(scene.GetEnvironment().sky.zenith, state.zenith) == 0.0f);
		CHECK(Difference(scene.GetEnvironment().fog.color, state.fog) == 0.0f);

		cycle.GetSettings().paused = true;
		cycle.Update(scene, sun, moon, 5.0f);
		CHECK(cycle.GetSettings().hour == doctest::Approx(1.0f));
	}

	TEST_CASE("Lights turn in steps")
	{
		Scene scene;
		const Entity sun = AddLight(scene, "Sun");
		const Entity moon = AddLight(scene, "Moon");

		DayNightCycle cycle;
		cycle.GetSettings().paused = true;
		cycle.Update(scene, sun, moon, 0.0f);
		const DirectX::XMFLOAT3 first = GetDirection(scene, sun);

		// a tenth of a step of 0.05 degrees, which is 12 seconds of the day
		cycle.GetSettings().hour += 0.00033f;
		cycle.Update(scene, sun, moon, 0.0f);
		CHECK(Difference(GetDirection(scene, sun), first) == 0.0f);

		cycle.GetSettings().hour += 0.0067f; // two steps
		cycle.Update(scene, sun, moon, 0.0f);
		CHECK(Difference(GetDirection(scene, sun), first) > 0.0001f);
	}
}
