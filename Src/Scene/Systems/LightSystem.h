#pragma once
#include "Ecs/Entity.h"
#include "Graphics/Data/DynamicConstantBuffer.h"

class Registry;

namespace LightSystem
{
	constexpr float shadowNearZ = 0.1f;
	constexpr float shadowFarZ = 400.0f;

	// buffer slots and six shadow views of every light. The oldest light gets index 0, which is the one shaded
	void Update(Registry& registry, unsigned int firstCameraSlot, bool forceChanged);

	// light positions are in the view space of the active camera. Unused slots are dark
	void WriteBuffers(const Registry& registry, Entity activeCamera, DynamicConstantBuffer::ArrayData& lightArray, DynamicConstantBuffer::ArrayData& cameraArray);
}
