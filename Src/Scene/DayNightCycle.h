#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Ecs/Entity.h"

class Scene;

// color at a height of the sun, which is the sine of its elevation
struct DayNightColorKey
{
	float sunHeight = 0.0f;
	DirectX::XMFLOAT3 color = {};
};

// sorted by height. Colors between keys are interpolated, outside of them the closest one is used
using DayNightColorTable = std::vector<DayNightColorKey>;

struct DayNightSettings
{
	float hour = 12.0f; // of the day, the sun rises at 6 and sets at 18
	float dayLength = 600.0f; // of 24 hours, in seconds
	bool paused = false;
	float sunTilt = DirectX::XM_PI / 6.0f; // of the path of the sun, from straight above towards +Z

	// the lights turn in steps of this angle, so shadows are not drawn again in every frame
	float directionStep = DirectX::XMConvertToRadians(0.05f);

	// lights fade to black between this height and the horizon
	float lightFadeHeight = 0.12f;

	DirectX::XMFLOAT3 moonLight = { 0.32f, 0.42f, 0.66f };
	DirectX::XMFLOAT3 moonDisc = { 0.72f, 0.76f, 0.84f };

	// lights
	DayNightColorTable sunLight = { { 0.0f, { 2.0f, 0.8f, 0.3f } }, { 0.2f, { 2.6f, 1.7f, 1.0f } }, { 0.55f, { 3.0f, 2.85f, 2.6f } } };
	DayNightColorTable sunDisc = { { 0.0f, { 1.0f, 0.45f, 0.15f } }, { 0.35f, { 1.0f, 0.95f, 0.82f } } };
	DayNightColorTable ambientSky = { { -0.2f, { 0.055f, 0.07f, 0.12f } }, { 0.0f, { 0.12f, 0.11f, 0.16f } }, { 0.4f, { 0.35f, 0.43f, 0.58f } } };
	DayNightColorTable ambientGround = { { -0.2f, { 0.028f, 0.032f, 0.048f } }, { 0.0f, { 0.07f, 0.05f, 0.045f } }, { 0.4f, { 0.22f, 0.19f, 0.15f } } };

	// sky and fog
	DayNightColorTable zenith = { { -0.2f, { 0.006f, 0.01f, 0.03f } }, { 0.0f, { 0.12f, 0.17f, 0.36f } }, { 0.4f, { 0.2f, 0.4f, 0.75f } } };
	DayNightColorTable horizon = { { -0.2f, { 0.025f, 0.035f, 0.07f } }, { 0.0f, { 0.85f, 0.45f, 0.24f } }, { 0.35f, { 0.6f, 0.72f, 0.88f } } };
	DayNightColorTable ground = { { -0.2f, { 0.008f, 0.009f, 0.012f } }, { 0.0f, { 0.14f, 0.1f, 0.09f } }, { 0.4f, { 0.28f, 0.26f, 0.23f } } };
	DayNightColorTable fog = { { -0.2f, { 0.02f, 0.03f, 0.055f } }, { 0.0f, { 0.6f, 0.4f, 0.32f } }, { 0.35f, { 0.6f, 0.68f, 0.78f } } };
};

// everything which depends on the hour of the day
struct DayNightState
{
	// the way the light travels, in the world
	DirectX::XMFLOAT3 sunDirection = {};
	DirectX::XMFLOAT3 moonDirection = {};

	// of the lights, at most one of them is not black
	DirectX::XMFLOAT3 sunLight = {};
	DirectX::XMFLOAT3 moonLight = {};

	DirectX::XMFLOAT3 sunDisc = {};
	DirectX::XMFLOAT3 moonDisc = {};
	DirectX::XMFLOAT3 ambientSky = {};
	DirectX::XMFLOAT3 ambientGround = {};
	DirectX::XMFLOAT3 zenith = {};
	DirectX::XMFLOAT3 horizon = {};
	DirectX::XMFLOAT3 ground = {};
	DirectX::XMFLOAT3 fog = {};
	float starAmount = 0.0f;
};

// moves sun and moon and colors the environment, without anything which needs a GPU
class DayNightCycle
{
public:
	DayNightCycle() = default;
	DayNightCycle(DayNightSettings settings);

public:
	DayNightSettings& GetSettings();
	const DayNightSettings& GetSettings() const;

	// hours outside of 0 to 24 wrap around
	DayNightState Evaluate(float hour) const;

	// advances the time unless paused, then writes to two entities with a DirectionalLightComponent and no parent, and to
	// the environment of the scene. Fog density and sky mode are left to the application. The sun has to be
	// created before the moon, since the gradient sky draws their discs at the first two directional lights
	void Update(Scene& scene, Entity sun, Entity moon, float deltaTime);

private:
	DayNightSettings m_settings;
};
