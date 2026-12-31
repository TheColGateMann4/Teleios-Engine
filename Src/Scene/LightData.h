#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "SceneLimits.h"

// what Lighting.hlsli reads, field by field. Positions and directions are in the view space of the active camera

struct PointLightData
{
	DirectX::XMFLOAT3 position = {};
	float range = 0.0f;
	DirectX::XMFLOAT3 color = {};
	float attenuationQuadratic = 0.0f;
	float attenuationLinear = 0.0f;
	float attenuationConstant = 1.0f;
	float nearZ = 0.0f; // of the shadow map
	float farZ = 0.0f;
	std::int32_t shadowIndex = -1; // cube of the shadow map array, -1 without one
	float padding[3] = {};
};
static_assert(sizeof(PointLightData) == 64);

struct SpotLightData
{
	DirectX::XMFLOAT3 position = {};
	float range = 0.0f;
	DirectX::XMFLOAT3 color = {};
	float attenuationQuadratic = 0.0f;
	DirectX::XMFLOAT3 direction = {};
	float attenuationLinear = 0.0f;
	float attenuationConstant = 1.0f;
	float cosInnerAngle = 1.0f;
	float cosOuterAngle = 1.0f;
	std::int32_t shadowIndex = -1; // slice of the shadow map array, -1 without one
};
static_assert(sizeof(SpotLightData) == 64);

struct DirectionalLightData
{
	DirectX::XMFLOAT3 direction = {}; // the way the light travels
	std::int32_t shadowIndex = -1; // 0 for the light with the cascades
	DirectX::XMFLOAT3 color = {};
	float padding1 = 0.0f;
};
static_assert(sizeof(DirectionalLightData) == 32);

struct SceneLightingData
{
	std::uint32_t pointLightCount = 0;
	std::uint32_t spotLightCount = 0;
	std::uint32_t directionalLightCount = 0;
	std::int32_t shadowPointLightIndex = -1; // oldest point light with a shadow, -1 without one. Shaders use shadowIndex
	DirectX::XMFLOAT3 ambientSky = {};
	std::uint32_t cascadesByPosition = 0; // 1 for cameras other than the one the cascades were fitted to
	DirectX::XMFLOAT3 ambientGround = {};
	float padding1 = 0.0f;
	std::array<DirectionalLightData, SceneLimits::maxDirectionalLights> directionalLights = {};
	DirectX::XMFLOAT4X4 inverseView = {};

	// from the view space of the camera to the clip space of a shadow map
	std::array<DirectX::XMFLOAT4X4, SceneLimits::maxSpotShadows> spotShadows = {};
	std::array<DirectX::XMFLOAT4X4, SceneLimits::cascadeCount> cascadeShadows = {};
	std::array<float, 4> cascadeEnds = {}; // view depth
	std::array<float, 4> cascadeTexelSizes = {}; // in the world

	// of SceneEnvironment, in the world
	DirectX::XMFLOAT3 fogColor = {};
	float fogDensity = 0.0f; // 0 without fog
	float fogStartDistance = 0.0f;
	float fogHeightFalloff = 0.0f;
	std::uint32_t skyMode = 0; // SkyMode
	float starAmount = 0.0f;
	DirectX::XMFLOAT3 skyZenith = {};
	float sunDiscSize = 0.0f;
	DirectX::XMFLOAT3 skyHorizon = {};
	float sunGlow = 0.0f;
	DirectX::XMFLOAT3 skyGround = {};
	float moonDiscSize = 0.0f;
	DirectX::XMFLOAT3 sunDiscColor = {};
	float padding2 = 0.0f;
	DirectX::XMFLOAT3 moonDiscColor = {};
	float padding3 = 0.0f;
};
static_assert(SceneLimits::cascadeCount == 4);
static_assert(sizeof(SceneLightingData) == 832);

// all of the light data of one frame
struct LightingData
{
	SceneLightingData scene;
	std::vector<PointLightData> pointLights;
	std::vector<SpotLightData> spotLights;
};
