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
};
static_assert(sizeof(PointLightData) == 48);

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
	float padding = 0.0f;
};
static_assert(sizeof(SpotLightData) == 64);

struct DirectionalLightData
{
	DirectX::XMFLOAT3 direction = {}; // the way the light travels
	float padding0 = 0.0f;
	DirectX::XMFLOAT3 color = {};
	float padding1 = 0.0f;
};
static_assert(sizeof(DirectionalLightData) == 32);

// light which comes from everywhere, by the direction of the surface in the world
struct AmbientLight
{
	DirectX::XMFLOAT3 sky = { 0.02f, 0.02f, 0.02f };
	DirectX::XMFLOAT3 ground = { 0.02f, 0.02f, 0.02f };
};

struct SceneLightingData
{
	std::uint32_t pointLightCount = 0;
	std::uint32_t spotLightCount = 0;
	std::uint32_t directionalLightCount = 0;
	std::int32_t shadowPointLightIndex = -1; // -1 without a point light shadow
	DirectX::XMFLOAT3 ambientSky = {};
	float padding0 = 0.0f;
	DirectX::XMFLOAT3 ambientGround = {};
	float padding1 = 0.0f;
	std::array<DirectionalLightData, SceneLimits::maxDirectionalLights> directionalLights = {};
	DirectX::XMFLOAT4X4 inverseView = {};
};
static_assert(sizeof(SceneLightingData) == 176);

// all of the light data of one frame
struct LightingData
{
	SceneLightingData scene;
	std::vector<PointLightData> pointLights;
	std::vector<SpotLightData> spotLights;
};
