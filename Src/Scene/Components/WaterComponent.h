#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// a flat rectangle of water around the position of the entity. Only the turn around Y is taken from the rotation, and the
// scale is ignored. It refracts what is below and reflects the colors of the sky and the lights, no objects.
// Seen from below it isn't drawn
struct WaterComponent
{
	// saved data
	DirectX::XMFLOAT2 size = { 20.0f, 20.0f }; // along X and Z, in meters
	DirectX::XMFLOAT3 color = { 0.015f, 0.09f, 0.11f }; // of deep water
	float clarity = 2.5f; // meters of view through the water after which about a third of the bed is left
	float waveSize = 2.2f; // length of the larger waves, in meters
	float waveStrength = 0.12f; // slope of the waves, 0 is a mirror
	float waveSpeed = 0.6f; // meters for each second
	float roughness = 0.08f;
};
