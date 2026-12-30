#include "DayNightCycle.h"

#include "Scene.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/TransformComponent.h"

#include <algorithm>
#include <cmath>

namespace
{
	float Wrap(float hour)
	{
		const float wrapped = std::fmod(hour, 24.0f);

		if (wrapped >= 0.0f)
			return wrapped;

		// a tiny negative value would round to 24
		return wrapped + 24.0f < 24.0f ? wrapped + 24.0f : 0.0f;
	}

	float SmoothStep(float begin, float end, float value)
	{
		const float part = std::clamp((value - begin) / (end - begin), 0.0f, 1.0f);

		return part * part * (3.0f - 2.0f * part);
	}

	DirectX::XMFLOAT3 Scale(DirectX::XMFLOAT3 color, float factor)
	{
		return { color.x * factor, color.y * factor, color.z * factor };
	}

	DirectX::XMFLOAT3 Sample(const DayNightColorTable& table, float sunHeight)
	{
		if (table.empty())
			return {};

		if (sunHeight <= table.front().sunHeight)
			return table.front().color;

		for (size_t i = 1; i < table.size(); i++)
		{
			const DayNightColorKey& previous = table[i - 1];
			const DayNightColorKey& next = table[i];

			if (sunHeight >= next.sunHeight)
				continue;

			const float part = (sunHeight - previous.sunHeight) / (next.sunHeight - previous.sunHeight);

			return { std::lerp(previous.color.x, next.color.x, part), std::lerp(previous.color.y, next.color.y, part), std::lerp(previous.color.z, next.color.z, part) };
		}

		return table.back().color;
	}

	// from the scene to the sun. 'angle' is 0 at sunrise, which is at +X
	DirectX::XMFLOAT3 GetSunPosition(float angle, float tilt)
	{
		return { std::cos(angle), std::sin(angle) * std::cos(tilt), std::sin(angle) * std::sin(tilt) };
	}

	float GetSunAngle(float hour)
	{
		return (Wrap(hour) - 6.0f) / 24.0f * DirectX::XM_2PI;
	}

	// turns the +Z of the entity to the direction
	void SetDirection(TransformComponent& transform, DirectX::XMFLOAT3 direction)
	{
		const float pitch = std::asin(std::clamp(-direction.y, -1.0f, 1.0f));
		const float yaw = std::atan2(direction.x, direction.z);

		// unchanged lights are left alone, so their shadows stay
		if (DirectX::XMVector4NearEqual(transform.GetQuaternionRotation(), DirectX::XMQuaternionRotationRollPitchYaw(pitch, yaw, 0.0f), DirectX::XMVectorReplicate(0.00001f)))
			return;

		transform.SetEulerRotation({ pitch, yaw, 0.0f });
	}
}

DayNightCycle::DayNightCycle(DayNightSettings settings)
	:
	m_settings(std::move(settings))
{

}

DayNightSettings& DayNightCycle::GetSettings()
{
	return m_settings;
}

const DayNightSettings& DayNightCycle::GetSettings() const
{
	return m_settings;
}

DayNightState DayNightCycle::Evaluate(float hour) const
{
	DayNightState state;

	const DirectX::XMFLOAT3 sunPosition = GetSunPosition(GetSunAngle(hour), m_settings.sunTilt);
	const float height = sunPosition.y;
	const float fadeHeight = std::max(m_settings.lightFadeHeight, 0.001f);

	// the moon is opposite to the sun
	state.sunDirection = Scale(sunPosition, -1.0f);
	state.moonDirection = sunPosition;

	// both are black at the horizon, where the cascades go from one to the other
	state.sunLight = Scale(Sample(m_settings.sunLight, height), SmoothStep(0.0f, fadeHeight, height));
	state.moonLight = Scale(m_settings.moonLight, SmoothStep(0.0f, fadeHeight, -height));

	// discs stay until they are behind the horizon
	state.sunDisc = Scale(Sample(m_settings.sunDisc, height), SmoothStep(-0.08f, -0.02f, height));
	state.moonDisc = Scale(m_settings.moonDisc, SmoothStep(-0.05f, 0.1f, -height));

	state.ambientSky = Sample(m_settings.ambientSky, height);
	state.ambientGround = Sample(m_settings.ambientGround, height);
	state.zenith = Sample(m_settings.zenith, height);
	state.horizon = Sample(m_settings.horizon, height);
	state.ground = Sample(m_settings.ground, height);
	state.fog = Sample(m_settings.fog, height);
	state.starAmount = SmoothStep(0.0f, 0.2f, -height);

	return state;
}

void DayNightCycle::Update(Scene& scene, Entity sun, Entity moon, float deltaTime)
{
	if (!m_settings.paused && m_settings.dayLength > 0.0f)
		m_settings.hour += deltaTime * 24.0f / m_settings.dayLength;

	m_settings.hour = Wrap(m_settings.hour);

	const DayNightState state = Evaluate(m_settings.hour);

	// directions of the last whole step
	float angle = GetSunAngle(m_settings.hour);

	if (m_settings.directionStep > 0.0f)
		angle = std::round(angle / m_settings.directionStep) * m_settings.directionStep;

	const DirectX::XMFLOAT3 sunPosition = GetSunPosition(angle, m_settings.sunTilt);

	const auto write = [&](Entity entity, DirectX::XMFLOAT3 color, DirectX::XMFLOAT3 direction)
		{
			if (!scene.IsAlive(entity))
				return;

			Registry& registry = scene.GetRegistry();

			registry.Get<DirectionalLightComponent>(entity).color = color;
			SetDirection(registry.Get<TransformComponent>(entity), direction);
		};

	write(sun, state.sunLight, Scale(sunPosition, -1.0f));
	write(moon, state.moonLight, sunPosition);

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.ambientSky = state.ambientSky;
	environment.ambientGround = state.ambientGround;
	environment.fog.color = state.fog;
	environment.sky.zenith = state.zenith;
	environment.sky.horizon = state.horizon;
	environment.sky.ground = state.ground;
	environment.sky.sunColor = state.sunDisc;
	environment.sky.moonColor = state.moonDisc;
	environment.sky.starAmount = state.starAmount;
}
