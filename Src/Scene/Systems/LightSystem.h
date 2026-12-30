#pragma once
#include "Ecs/Entity.h"
#include "Graphics/Data/DynamicConstantBuffer.h"
#include "Scene/LightData.h"

class Registry;

// lights on the CPU, without anything which needs a GPU
namespace LightSystem
{
	constexpr float shadowNearZ = 0.1f;
	constexpr float shadowFarZ = 400.0f;

	// oldest living point light which casts shadows, the only one with a shadow. Null without one
	Entity GetShadowLight(const Registry& registry);

	// buffer slots of every light, oldest first, and six shadow views of the shadow light
	void Update(Registry& registry, bool forceChanged);

	// needs the slots of Update and the view of the active camera
	void WriteLighting(const Registry& registry, Entity activeCamera, const AmbientLight& ambient, LightingData& lighting);

	// matrices of the shadow views, into their slots of the camera buffer
	void WriteShadowCameras(const Registry& registry, DynamicConstantBuffer::ArrayData& cameraArray);
}
