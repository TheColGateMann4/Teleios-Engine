#pragma once
#include "Includes/CppIncludes.h"

class RootSignatureConstants;

// unlit ball drawn at a point light
struct LightSphereComponent
{
	// saved data
	float diameter = 0.5f;
	unsigned int tesselation = 21;

	// runtime data
	std::shared_ptr<RootSignatureConstants> lightIndexConstant;
};
